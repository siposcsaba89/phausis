#include "workspace_support.h"
#include <atomic>
#include <core/export.h>
#include <core/photo_names.h>
#include <latch>
#include <semaphore>
#include <thread>

namespace
{
class Threads : public WorkspaceTest
{
protected:
    Threads()
    {
        for (int i = 0; i < PHOTOS; ++i)
        {
            photos.push_back({fs::path(testPath("D:/photos")) / (std::to_string(i) + ".CR2")});
            addPhoto(photos.back());
        }
        restart(4);
    }
    ~Threads() override
    {
        workspace.reset();
    }

    void restart(size_t max_documents)
    {
        workspace.reset();
        pool = std::make_shared<core::WorkerThreads>(4);
        core::Services with_threads = services();
        with_threads.workers = pool;
        with_threads.now = std::chrono::steady_clock::now;
        with_threads.wake = [this] { signal.release(); };
        workspace = std::make_unique<core::Workspace>(std::move(with_threads),
            core::WorkspaceSettings{.max_documents = max_documents, .save_delay = 0ms});
    }

    void runUntil(const std::function<bool()> & finished)
    {
        workspace->runPending();
        while (!finished())
        {
            signal.acquire();
            workspace->runPending();
        }
    }

    static const int PHOTOS = 12;
    std::vector<model::PhotoId> photos;
    std::counting_semaphore<> signal{0};
    std::shared_ptr<core::WorkerThreads> pool;
};
}

TEST_F(Threads, ManyPhotosAreEditedCopiedReleasedAndSaved)
{
    std::map<model::PhotoId, std::vector<int>> order;
    std::map<model::PhotoId, std::vector<int>> expected;
    int done = 0, submitted = 0;
    for (int round = 1; round <= 5; ++round)
        for (int i = 0; i < PHOTOS; ++i)
        {
            expected[photos[i]].push_back(round);
            submitted += 2;
            setExposure(photos[i], float(round), [&, i, round](const auto & result) {
                EXPECT_TRUE(result);
                order[photos[i]].push_back(round);
                ++done;
            });
            core::copySettings(*workspace, photos[i], photos[(i * 5 + round) % PHOTOS], {param::exposure},
                               Actor::Ai, [&](const auto & result) {
                                   EXPECT_TRUE(result);
                                   ++done;
                               });
        }
    runUntil([&] { return done == submitted; });
    EXPECT_EQ(order, expected);
    workspace->waitUntilClosed();
    EXPECT_EQ(done, submitted);
    for (const model::PhotoId & photo : photos)
        EXPECT_TRUE(files->files.contains(editOf(photo)));
}

TEST_F(Threads, PostArrivesFromOtherThreadsInTheOrderOfEach)
{
    const int count = 200;
    std::vector<int> received[3];
    int total = 0;
    std::vector<std::jthread> threads;
    for (int t = 0; t < 3; ++t)
        threads.emplace_back([&, t] {
            for (int i = 0; i < count; ++i)
                workspace->post([&, t, i] {
                    received[t].push_back(i);
                    ++total;
                });
        });
    runUntil([&] { return total == 3 * count; });
    for (const auto & numbers : received)
        EXPECT_TRUE(std::ranges::is_sorted(numbers));
}

TEST_F(Threads, CloseWaitsForSaves)
{
    std::vector<Outcome> outcomes(PHOTOS);
    core::load(*workspace, photos[0], nullptr);
    for (int i = 0; i < PHOTOS; ++i)
        setExposure(photos[i], 1.0f, outcomes[i].done());
    workspace->runPending();
    workspace->waitUntilClosed();
    EXPECT_TRUE(workspace->isClosed());
    for (int i = 0; i < PHOTOS; ++i)
    {
        EXPECT_EQ(outcomes[i].calls, 1);
        EXPECT_EQ(outcomes[i].succeeded(), files->files.contains(editOf(photos[i])));
    }
}

TEST_F(Threads, CloseDuringAnExportLeavesOnlyFilesWithAResult)
{
    const uint64_t number = core::startExport(*workspace, photos, {testPath("D:/exports")}).value();
    runUntil([&] { return workspace->jobs().find(number)->finishedItems() >= 3; });
    workspace->waitUntilClosed();
    const core::Job & job = *workspace->jobs().find(number);
    EXPECT_TRUE(job.isFinished());
    EXPECT_EQ(std::ranges::count_if(job.items, [](const core::JobItem & item) { return item.result->has_value(); }),
        std::ranges::count(files->files, fs::path(testPath("D:/exports")), [](const auto & file) { return file.first.parent_path(); }));
}

TEST_F(Threads, DestroyingWhileLoadsAndProbesRun)
{
    std::vector<Outcome> outcomes(PHOTOS);
    Outcome picker;
    bool ready = false;
    core::load(*workspace, A, [&](const auto &) { ready = true; });
    runUntil([&] { return ready; });
    core::setWhiteBalanceFromPoint(*workspace, A, workspace->find(A)->revision(), {}, 0.1f, Actor::User,
                                   picker.done());
    workspace->runPending();
    std::latch started(1);
    std::jthread answer([&] {
        started.count_down();
        renderer->probes.at(0).done(Eigen::Vector3f(0.6f, 1.0f, 0.6f));
    });
    started.wait();
    for (int i = 0; i < PHOTOS; ++i)
        setExposure(photos[i], 1.0f, outcomes[i].done());
    workspace.reset();
    pool.reset();
    for (const Outcome & outcome : outcomes)
        EXPECT_EQ(outcome.calls, 1);
    EXPECT_EQ(picker.calls, 1);
}

TEST_F(Threads, WorkThatGoesOnDoesNotKeepTheWorkers)
{
    const fs::path unread = testPath("D:/photos/unread.CR2");
    files->files[unread] = "pixels";
    std::latch reading(1), go(1);
    source->metadata_of = [&](const fs::path &) -> std::optional<model::Metadata> {
        reading.count_down();
        go.wait();
        return std::nullopt;
    };
    core::readNameFacts(*workspace, {{{unread}}}, true, nullptr, nullptr, nullptr);
    workspace->runPending();
    reading.wait();
    workspace.reset();
    const std::weak_ptr<core::WorkerThreads> workers_left = pool;
    std::jthread later([&] {
        std::this_thread::sleep_for(20ms);
        go.count_down();
    });
    pool.reset();
    EXPECT_TRUE(workers_left.expired()) << "a worker would have to wait for itself";
}

TEST(WorkerThreads, SavesOvertakeWaitingLoads)
{
    std::vector<int> order;
    std::latch running(1), go(1), finished(3);
    core::WorkerThreads workers(1);
    workers.run(core::WorkKind::Load, [&] {
        running.count_down();
        go.wait();
    });
    running.wait();
    for (const auto & [kind, number] : {std::pair(core::WorkKind::Load, 1), std::pair(core::WorkKind::Load, 2),
                                       std::pair(core::WorkKind::Save, 3)})
        workers.run(kind, [&, number] {
            order.push_back(number);
            finished.count_down();
        });
    go.count_down();
    finished.wait();
    EXPECT_EQ(order, (std::vector<int>{3, 1, 2}));
}

TEST(WorkerThreads, DestructorWaitsForRunningWork)
{
    std::atomic<bool> finished = false;
    std::latch running(1);
    {
        core::WorkerThreads workers(1);
        workers.run(core::WorkKind::Load, [&] {
            running.count_down();
            finished = true;
        });
        running.wait();
    }
    EXPECT_TRUE(finished);
}
