#include <atomic>
#include <semaphore>
#include <thread>
#include "fake_gpu.h"
#include "scheduler.h"

namespace
{
const model::PhotoId A{"A"}, B{"B"}, C{"C"};
const size_t PHOTO_BYTES = 100 * 80 * 10 + 100 * 80 * 8 / 3 + 100 * 80 * 16; /// with its smaller versions and the light base
const model::Size LARGE{4096, 4096}; /// at least 8 strips

class SchedulerTest : public testing::Test
{
protected:
    SchedulerTest()
    {
        for (const model::PhotoId & photo : {A, B, C})
            addPhoto(photo);
        start();
    }
    ~SchedulerTest() override
    {
        gate.release(1000);
    }

    void addPhoto(const model::PhotoId & photo)
    {
        std::vector<std::byte> samples(100 * 80 * 2);
        samples[0] = std::byte(photo.path.string()[0]);
        source->add(photo, testInfo(100, 80), std::move(samples));
    }
    void start(size_t photo_memory = PHOTO_BYTES * 10, render::MemoryRules memory = {})
    {
        renderer.reset();
        renderer = std::make_unique<render::Scheduler>(source, [this] { return std::make_unique<FakeGpu>(gpu); }, photo_memory, nullptr,
            std::move(memory));
    }
    static model::RenderRequest withDetail(model::RenderRequest request)
    {
        request.state = std::make_shared<model::EditState>();
        return request;
    }
    void load(const model::PhotoId & photo)
    {
        ImageAnswer answer;
        renderer->render(request(photo), answer.done());
        ASSERT_TRUE(answer.succeeded());
    }
    /// The render thread waits once at the start of the given step until gate.release().
    void stopAt(const std::string & step)
    {
        was_stopped = false;
        gpu.on_step = [this, step](const std::string & current) {
            if (current != step || was_stopped.exchange(true))
                return;
            reached.release();
            gate.acquire();
        };
    }
    static model::RenderRequest withView(model::RenderRequest request, uint64_t view)
    {
        request.view = model::ViewId(view);
        return request;
    }
    std::vector<std::string> stepsAfter(size_t count) const
    {
        const auto steps = gpu.steps();
        return {steps.begin() + std::ptrdiff_t(count), steps.end()};
    }

    FakeGpuState gpu;
    std::atomic<bool> was_stopped = false;
    std::counting_semaphore<> reached{0};
    std::counting_semaphore<> gate{0};
    const std::shared_ptr<TestSource> source = std::make_shared<TestSource>();
    std::unique_ptr<render::Scheduler> renderer;
};
}

TEST_F(SchedulerTest, PutsTheStripsTogether)
{
    for (const OutputFormat format : {OutputFormat::Rgb8, OutputFormat::Rgba8, OutputFormat::Rgb16})
    {
        auto large = request(A, {3000, 2501}, Priority::Export);
        large.format = format;
        ImageAnswer answer;
        renderer->render(large, answer.done());
        ASSERT_TRUE(answer.succeeded());
        const model::Image & image = answer.get()->image;
        EXPECT_EQ(image.size, large.output_size);
        EXPECT_EQ(image.format, format);
        const size_t row_bytes = 3000 * render::pixelSize(format);
        ASSERT_EQ(image.pixels.size(), row_bytes * 2501);
        for (size_t row = 0; row < 2501; ++row)
        {
            ASSERT_EQ(image.pixels[row * row_bytes], std::byte(row));
            ASSERT_EQ(image.pixels[(row + 1) * row_bytes - 1], std::byte(row));
        }
    }
    EXPECT_GT(gpu.steps().size(), 6u);
}

TEST_F(SchedulerTest, OnlyPreviewsHaveStatistics)
{
    for (const Priority priority : {Priority::VisiblePreview, Priority::VisibleThumbnail, Priority::Export, Priority::Analysis})
    {
        ImageAnswer answer;
        renderer->render(request(A, LARGE, priority), answer.done());
        ASSERT_TRUE(answer.succeeded());
        const auto & statistics = answer.get()->statistics;
        ASSERT_EQ(statistics.has_value(), priority == Priority::VisiblePreview);
        if (statistics)
        {
            EXPECT_EQ(statistics->histogram[1][7], 4096u * 4096u);
            EXPECT_EQ(statistics->histogram[0][7], 0u);
            EXPECT_FLOAT_EQ(statistics->clipped_share, 0.25f);
        }
    }
}

TEST_F(SchedulerTest, OnlyRequestsForTheWindowUseItsImages)
{
    struct Image : render::WindowImage
    {
        VkImage image() const override { return nullptr; }
        VkImageView view() const override { return nullptr; }
    };
    struct Window : render::Display
    {
        const napalm::vulkan::SharedDevice & device() const override { return shared; }
        std::shared_ptr<render::WindowImage> take(model::Size) override
        {
            return closed ? nullptr : std::make_shared<Image>();
        }
        napalm::vulkan::SharedDevice shared;
        std::atomic<bool> closed = false;
    };
    const auto window = std::make_shared<Window>();
    renderer.reset();
    renderer = std::make_unique<render::Scheduler>(source, [this] { return std::make_unique<FakeGpu>(gpu); }, PHOTO_BYTES, window);
    auto for_window = request(A);
    for_window.format = model::OutputFormat::Rgba8;
    const auto in_memory = for_window;
    for_window.for_window = true;

    ImageAnswer shown, pixels, late;
    renderer->render(for_window, shown.done());
    ASSERT_TRUE(shown.succeeded());
    EXPECT_TRUE(shown.get()->display_image);
    EXPECT_TRUE(shown.get()->image.pixels.empty());
    ASSERT_TRUE(shown.get()->statistics);
    EXPECT_GT(shown.get()->statistics->histogram[1][7], 0u);
    renderer->render(in_memory, pixels.done());
    ASSERT_TRUE(pixels.succeeded());
    EXPECT_FALSE(pixels.get()->display_image);
    EXPECT_FALSE(pixels.get()->image.pixels.empty());
    window->closed = true;
    renderer->render(for_window, late.done());
    EXPECT_EQ(late.get().error().code, model::ErrorCode::Cancelled);
}

TEST_F(SchedulerTest, ImportantRequestsComeFirst)
{
    load(A);
    stopAt("render A 0");
    ImageAnswer running, analysis, exported, exported_later, thumbnail, preview;
    renderer->render(request(A), running.done());
    reached.acquire();
    std::vector<std::string> order;
    const auto noted = [&](const char * name, ImageAnswer & answer) {
        return [&order, name, done = answer.done()](model::Result<model::RenderResult> result) {
            order.push_back(name);
            done(std::move(result));
        };
    };
    renderer->render(request(A, {60, 40}, Priority::Analysis), noted("analysis", analysis));
    renderer->render(request(A, {60, 40}, Priority::Export), noted("export", exported));
    renderer->render(request(A, {60, 40}, Priority::Export), noted("later export", exported_later));
    renderer->render(request(A, {60, 40}, Priority::VisibleThumbnail), noted("thumbnail", thumbnail));
    renderer->render(request(A), noted("preview", preview));
    gate.release();
    EXPECT_TRUE(analysis.succeeded());
    EXPECT_EQ(order, (std::vector<std::string>{"preview", "thumbnail", "export", "later export", "analysis"}));
}

TEST_F(SchedulerTest, NewRequestReplacesTheWaitingOneOfItsView)
{
    load(A);
    stopAt("render A 0");
    ImageAnswer started, old, other_view, without_view, newest;
    renderer->render(withView(request(A), 1), started.done());
    reached.acquire();
    renderer->render(withView(request(A), 1), old.done());
    renderer->render(withView(request(A), 2), other_view.done());
    renderer->render(request(A), without_view.done());
    renderer->render(withView(request(A, {61, 40}), 1), newest.done());
    EXPECT_FALSE(old.isThere());
    gate.release();
    EXPECT_EQ(old.error(), ErrorCode::Replaced);
    EXPECT_TRUE(started.succeeded());
    EXPECT_TRUE(other_view.succeeded());
    EXPECT_TRUE(without_view.succeeded());
    ASSERT_TRUE(newest.succeeded());
    EXPECT_EQ(newest.get()->image.size.width, 61);
}

TEST_F(SchedulerTest, ReplacesAlsoWhenThePriorityOrThePhotoIsAnother)
{
    load(A);
    stopAt("render A 0");
    ImageAnswer started, old, newest, thumbnail;
    renderer->render(request(A), started.done());
    reached.acquire();
    renderer->render(withView(request(A), 1), old.done());
    renderer->render(request(A, {60, 40}, Priority::VisibleThumbnail), thumbnail.done());
    renderer->render(withView(request(B, {60, 40}, Priority::Export), 1), newest.done());
    gate.release();
    EXPECT_EQ(old.error(), ErrorCode::Replaced);
    EXPECT_TRUE(thumbnail.succeeded());
    EXPECT_TRUE(newest.succeeded());
}

TEST_F(SchedulerTest, DataOfAReplacedPhotoIsNotUploaded)
{
    std::promise<void> read_b;
    source->block(B, read_b.get_future().share());
    ImageAnswer old, newest;
    renderer->render(withView(request(B), 1), old.done());
    renderer->render(withView(request(A), 1), newest.done());
    EXPECT_TRUE(newest.succeeded());
    EXPECT_EQ(old.error(), ErrorCode::Replaced);
    read_b.set_value();
    load(C);
    const auto steps = gpu.steps();
    EXPECT_EQ(std::ranges::count(steps, "load B"), 0);
}

TEST_F(SchedulerTest, PreviewRunsBetweenTheStripsOfAnExport)
{
    load(A);
    load(B);
    const size_t before = gpu.steps().size();
    stopAt("render A 0");
    ImageAnswer exported, preview;
    renderer->render(request(A, LARGE, Priority::Export), exported.done());
    reached.acquire();
    renderer->render(request(B), preview.done());
    gate.release();
    EXPECT_TRUE(exported.succeeded());
    EXPECT_TRUE(preview.succeeded());
    const auto steps = stepsAfter(before);
    ASSERT_GT(steps.size(), 3u);
    EXPECT_EQ(steps[0], "render A 0");
    EXPECT_EQ(steps[1], "render B 0");
    EXPECT_TRUE(steps[2].starts_with("render A "));
}

TEST_F(SchedulerTest, DetailWorkComesBeforeTheFinishedPicture)
{
    gpu.has_detail_work = true;
    const auto sharpened = [](model::RenderRequest request, float sharpening) {
        auto state = std::make_shared<model::EditState>(*request.state);
        state->detail.sharpening = sharpening;
        request.state = state;
        return request;
    };
    auto quick = withView(sharpened(request(A), 60.0f), 1);
    quick.may_be_unfinished = true;
    ImageAnswer first, finished, again, thumbnail;
    renderer->render(quick, first.done());
    ASSERT_TRUE(first.succeeded());
    EXPECT_FALSE(first.get()->finished);

    const size_t count = gpu.steps().size();
    renderer->render(sharpened(request(A), 60.0f), finished.done());
    ASSERT_TRUE(finished.succeeded());
    EXPECT_TRUE(finished.get()->finished);
    EXPECT_EQ(stepsAfter(count), (std::vector<std::string>{"detail A", "detail A", "detail A", "render A 0"}));
    renderer->render(quick, again.done());
    ASSERT_TRUE(again.succeeded());
    EXPECT_TRUE(again.get()->finished);
    renderer->render(sharpened(request(A, {60, 40}, Priority::VisibleThumbnail), 10.0f), thumbnail.done());
    ASSERT_TRUE(thumbnail.succeeded());
    EXPECT_EQ(gpu.steps().back(), "render A 0");
    EXPECT_EQ(gpu.steps().size(), count + 6);
}

TEST_F(SchedulerTest, PhotoIsShownWithoutDetailWhenTheMemoryIsTooSmall)
{
    gpu.has_detail_work = true;
    gpu.has_memory_for_detail = false;
    auto wanted = request(A);
    wanted.state = std::make_shared<model::EditState>();
    auto quick = wanted;
    quick.may_be_unfinished = true;
    ImageAnswer first, finished, again, off;
    renderer->render(quick, first.done());
    ASSERT_TRUE(first.succeeded());
    EXPECT_FALSE(first.get()->finished);
    EXPECT_FALSE(first.get()->detail_skipped);
    renderer->render(wanted, finished.done());
    ASSERT_TRUE(finished.succeeded());
    EXPECT_TRUE(finished.get()->detail_skipped);
    renderer->render(quick, again.done());
    ASSERT_TRUE(again.succeeded());
    EXPECT_TRUE(again.get()->finished) << "it is not tried again and again";
    EXPECT_TRUE(again.get()->detail_skipped);
    auto without_detail = wanted;
    auto state = std::make_shared<model::EditState>();
    state->detail = NO_DETAIL;
    state->detail.highlights = true;
    without_detail.state = state;
    renderer->render(without_detail, off.done());
    ASSERT_TRUE(off.succeeded());
    EXPECT_FALSE(off.get()->detail_skipped);
    EXPECT_EQ(gpu.created, 1);
    EXPECT_EQ(std::ranges::count(gpu.steps(), "detail A"), 1);
}

TEST_F(SchedulerTest, HighlightsAreRightEvenInUnfinishedPictures)
{
    gpu.has_detail_work = true;
    auto repaired = request(A, {60, 40}, Priority::VisibleThumbnail);
    auto state = std::make_shared<model::EditState>();
    state->detail.highlights = true;
    repaired.state = state;
    ImageAnswer first, second, third;
    renderer->render(repaired, first.done());
    ASSERT_TRUE(first.succeeded());
    const size_t count = gpu.steps().size();
    renderer->render(request(A, {60, 40}, Priority::VisibleThumbnail), second.done());
    ASSERT_TRUE(second.succeeded());
    renderer->render(repaired, third.done());
    ASSERT_TRUE(third.succeeded());
    EXPECT_EQ(stepsAfter(count), (std::vector<std::string>{"detail A", "render A 0", "detail A", "render A 0"}));
}

TEST_F(SchedulerTest, ComparedPhotoKeepsTheDetailOfBothSides)
{
    gpu.has_detail_work = true;
    const auto sharpened = [](float sharpening) {
        auto wanted = request(A);
        auto state = std::make_shared<model::EditState>(*wanted.state);
        state->detail.sharpening = sharpening;
        wanted.state = state;
        return wanted;
    };
    const auto edited = sharpened(60.0f), before = sharpened(30.0f), next = sharpened(70.0f);
    const auto detailSteps = [&](const model::RenderRequest & wanted) {
        const size_t count = gpu.steps().size();
        ImageAnswer answer;
        renderer->render(wanted, answer.done());
        EXPECT_TRUE(answer.succeeded());
        EXPECT_TRUE(answer.get()->finished);
        return std::ranges::count(stepsAfter(count), "detail A");
    };
    renderer->compare(A, edited.state, before.state);
    EXPECT_EQ(detailSteps(edited), 3);
    EXPECT_EQ(detailSteps(before), 3);
    EXPECT_EQ(detailSteps(edited), 0);
    EXPECT_EQ(detailSteps(before), 0);
    renderer->compare(A, next.state, before.state);
    EXPECT_EQ(detailSteps(next), 3);
    EXPECT_EQ(detailSteps(before), 0);
    EXPECT_EQ(std::ranges::count(gpu.steps(), "drop"), 0);

    renderer->compare(A, next.state, nullptr);
    EXPECT_EQ(detailSteps(next), 0);
    EXPECT_EQ(std::ranges::count(gpu.steps(), "drop"), 1);
    EXPECT_EQ(detailSteps(before), 3);

    gpu.has_memory_for_two = false;
    renderer->compare(A, edited.state, before.state);
    EXPECT_EQ(detailSteps(edited), 3);
    EXPECT_EQ(detailSteps(before), 3);
    EXPECT_EQ(detailSteps(before), 0);
}

TEST_F(SchedulerTest, NewSettingsReplaceARequestDuringItsDetailWork)
{
    gpu.has_detail_work = true;
    load(A);
    auto state = std::make_shared<model::EditState>();
    auto slow = withView(request(A), 1);
    slow.state = state;
    auto quick = slow;
    quick.may_be_unfinished = true;
    stopAt("detail A");
    ImageAnswer replaced, next;
    renderer->render(slow, replaced.done());
    reached.acquire();
    renderer->render(quick, next.done());
    gate.release();
    EXPECT_EQ(replaced.error(), ErrorCode::Replaced);
    ASSERT_TRUE(next.succeeded());
    EXPECT_FALSE(next.get()->finished);
}

TEST_F(SchedulerTest, SlowFileDoesNotHoldUpALoadedPhoto)
{
    load(A);
    std::promise<void> read_b, read_c;
    source->block(B, read_b.get_future().share());
    source->block(C, read_c.get_future().share());
    ImageAnswer visible, exported, preview;
    renderer->render(request(B), visible.done());
    renderer->render(request(C, {60, 40}, Priority::Export), exported.done());
    renderer->render(request(A), preview.done());
    EXPECT_TRUE(preview.succeeded());
    EXPECT_FALSE(visible.isThere());
    EXPECT_FALSE(exported.isThere());
    read_b.set_value();
    read_c.set_value();
    EXPECT_TRUE(visible.succeeded());
    EXPECT_TRUE(exported.succeeded());
}

TEST_F(SchedulerTest, SlowFileOfAnExportDoesNotHoldUpAPhotoThatIsNotLoaded)
{
    std::promise<void> read_b;
    source->block(B, read_b.get_future().share());
    ImageAnswer exported, second_export, preview;
    renderer->render(request(B, {60, 40}, Priority::Export), exported.done());
    renderer->render(request(C, {60, 40}, Priority::Export), second_export.done());
    renderer->render(request(A), preview.done());
    EXPECT_TRUE(preview.succeeded());
    EXPECT_FALSE(exported.isThere());
    read_b.set_value();
    EXPECT_TRUE(exported.succeeded());
    EXPECT_TRUE(second_export.succeeded());
}

TEST_F(SchedulerTest, ReadsOnlyOnePhotoAhead)
{
    std::vector<std::unique_ptr<ImageAnswer>> answers;
    stopAt("load a");
    for (char name = 'a'; name < 'k'; ++name)
    {
        const model::PhotoId photo{std::string(1, name)};
        addPhoto(photo);
        answers.push_back(std::make_unique<ImageAnswer>());
        renderer->render(request(photo, {60, 40}, Priority::Export), answers.back()->done());
    }
    reached.acquire();
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(source->allReads(), 2);
    gate.release();
    for (const auto & answer : answers)
        EXPECT_TRUE(answer->succeeded());
}

TEST_F(SchedulerTest, FailedReadEndsAllRequestsOfThePhoto)
{
    source->fail(B, model::Error{ErrorCode::AccessDenied, "no permission"});
    load(A);
    stopAt("render A 0");
    ImageAnswer started, image, exported;
    ColourAnswer colour;
    renderer->render(request(A), started.done());
    reached.acquire();
    renderer->render(request(B), image.done());
    renderer->render(request(B, {60, 40}, Priority::Export), exported.done());
    renderer->probe(B, {0.5f, 0.5f}, 0.1f, colour.done());
    gate.release();
    EXPECT_EQ(image.error(), ErrorCode::AccessDenied);
    EXPECT_EQ(exported.error(), ErrorCode::AccessDenied);
    EXPECT_EQ(colour.error(), ErrorCode::AccessDenied);

    source->fail(B, std::nullopt);
    load(B);
}

TEST_F(SchedulerTest, RejectsDamagedPhotos)
{
    const model::PhotoId photo{"X"};
    source->add(photo, testInfo(100, 80), std::vector<std::byte>(100 * 80 * 2 - 1));
    ImageAnswer short_data, bad_area, large;
    renderer->render(request(photo), short_data.done());
    EXPECT_EQ(short_data.error(), ErrorCode::Corrupt);

    auto info = testInfo(100, 80);
    info.sensor.linearization.active_area = {10, 0, 100, 80};
    source->add(photo, info, std::vector<std::byte>(100 * 80 * 2));
    renderer->render(request(photo), bad_area.done());
    EXPECT_EQ(bad_area.error(), ErrorCode::Corrupt);

    gpu.max_image_size = {99, 99};
    renderer->render(request(A), large.done());
    EXPECT_EQ(large.error(), ErrorCode::Unsupported);
    EXPECT_EQ(gpu.steps().size(), 0u);
}

TEST_F(SchedulerTest, InvalidRequestsNeverReachTheGpu)
{
    auto bad = request(A);
    bad.region.width = 0.0f;
    ImageAnswer region, wide;
    ColourAnswer point;
    renderer->render(bad, region.done());
    EXPECT_EQ(region.error(), ErrorCode::InvalidValue);
    renderer->probe(A, {0.5f, 1.5f}, 0.1f, point.done());
    EXPECT_EQ(point.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(source->allReads(), 0);

    renderer->render(request(A, {20001, 5}), wide.done());
    EXPECT_EQ(wide.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(gpu.steps(), std::vector<std::string>{"load A"});
}

TEST_F(SchedulerTest, RepeatsOnceAfterAGpuFailure)
{
    std::atomic<int> failures = 1;
    load(B);
    gpu.on_step = [&](const std::string & step) {
        if (step.starts_with("render A") && step != "render A 0" && failures-- > 0)
            throw std::runtime_error("device lost");
    };
    const size_t before = gpu.steps().size();
    ImageAnswer answer;
    renderer->render(request(A, LARGE, Priority::Export), answer.done());
    ASSERT_TRUE(answer.succeeded());
    for (size_t row = 0; row < 4096; ++row)
        ASSERT_EQ(answer.get()->image.pixels[row * 4096 * 4], std::byte(row));
    EXPECT_EQ(gpu.created, 2);
    EXPECT_EQ(source->reads(A), 2);
    const auto steps = stepsAfter(before);
    EXPECT_EQ(std::ranges::count(steps, "render A 0"), 1) << "finished strips are kept";
    load(B);
    EXPECT_EQ(source->reads(B), 2) << "all images of the old context are lost";
}

TEST_F(SchedulerTest, ReportsTheSecondGpuFailure)
{
    std::atomic<bool> broken = true;
    gpu.on_step = [&](const std::string & step) {
        if (broken && step.ends_with("A"))
            throw std::runtime_error("device lost");
    };
    ImageAnswer bad, good;
    renderer->render(request(A), bad.done());
    renderer->render(request(B, {60, 40}, Priority::Export), good.done());
    ASSERT_EQ(bad.error(), ErrorCode::GpuFailure);
    EXPECT_NE(bad.get().error().message.find("device lost"), std::string::npos);
    EXPECT_TRUE(good.succeeded());
    EXPECT_EQ(source->reads(A), 2);
    broken = false;
    load(A);
}

TEST_F(SchedulerTest, RequestReplacedDuringItsSecondFailureEndsOnce)
{
    std::atomic<int> loads = 0;
    gpu.on_step = [&](const std::string & step) {
        if (step != "load A")
            return;
        if (++loads == 2)
        {
            reached.release();
            gate.acquire();
        }
        throw std::runtime_error("device lost");
    };
    std::atomic<int> calls = 0;
    ImageAnswer old, newest;
    renderer->render(withView(request(A), 1), [&, done = old.done()](model::Result<model::RenderResult> result) {
        ++calls;
        done(std::move(result));
    });
    reached.acquire();
    renderer->render(withView(request(B), 1), newest.done());
    gate.release();
    EXPECT_TRUE(newest.succeeded());
    EXPECT_EQ(old.error(), ErrorCode::Replaced);
    EXPECT_EQ(calls, 1);
}

TEST_F(SchedulerTest, ReportsThatNoContextCanBeCreated)
{
    gpu.on_create = [] { throw std::runtime_error("no device"); };
    ImageAnswer image;
    ColourAnswer colour;
    renderer->render(request(A), image.done());
    renderer->probe(A, {0.5f, 0.5f}, 0.1f, colour.done());
    EXPECT_EQ(image.error(), ErrorCode::GpuFailure);
    EXPECT_EQ(colour.error(), ErrorCode::GpuFailure);
    gpu.on_create = [] {};
    load(A);
}

TEST_F(SchedulerTest, TooLittleMemoryIsNotRepeated)
{
    gpu.on_step = [](const std::string & step) {
        if (step == "render A 0")
            throw std::bad_alloc();
    };
    ImageAnswer answer;
    renderer->render(request(A), answer.done());
    EXPECT_EQ(answer.error(), ErrorCode::OutOfMemory);
    EXPECT_EQ(gpu.created, 1);
}

TEST_F(SchedulerTest, ReplacedRequestIsAnsweredOnceWhenItsDetailHasTooLittleMemory)
{
    gpu.has_detail_work = true;
    gpu.on_step = [&](const std::string & step) {
        if (step != "detail A")
            return;
        reached.release();
        gate.acquire();
        throw std::bad_alloc();
    };
    std::atomic<int> calls = 0;
    ImageAnswer old, newest;
    auto sharpened = withView(request(A), 1);
    auto state = std::make_shared<model::EditState>();
    state->detail.sharpening = 60.0f;
    sharpened.state = state;
    renderer->render(sharpened, [&, done = old.done()](model::Result<model::RenderResult> result) {
        ++calls;
        done(std::move(result));
    });
    reached.acquire();
    renderer->render(withView(request(B), 1), newest.done());
    gate.release();
    EXPECT_TRUE(newest.succeeded());
    EXPECT_EQ(old.error(), ErrorCode::Replaced);
    EXPECT_EQ(calls, 1);
}

TEST_F(SchedulerTest, KeepsPhotosUpToTheLimit)
{
    start(PHOTO_BYTES * 2);
    load(A);
    load(B);
    load(A);
    load(C);
    EXPECT_EQ(gpu.photos, 2);
    load(A);
    EXPECT_EQ(source->reads(A), 1);
    load(B);
    EXPECT_EQ(source->reads(B), 2) << "the photo that was not used for the longest time is dropped";
    EXPECT_EQ(gpu.most_photos, 2);
}

TEST_F(SchedulerTest, ForgottenPhotoIsReadAgain)
{
    load(A);
    renderer->forget(A);
    load(A);
    EXPECT_EQ(source->reads(A), 2);
    EXPECT_EQ(gpu.photos, 1);

    stopAt("render A 0");
    ImageAnswer running, waiting, later;
    renderer->render(request(A, LARGE, Priority::Export), running.done());
    reached.acquire();
    renderer->render(request(A), waiting.done());
    renderer->forget(A);
    renderer->render(request(A), later.done());
    gate.release();
    EXPECT_TRUE(running.succeeded()) << "it ends with the file it has started with";
    EXPECT_EQ(waiting.error(), ErrorCode::NotFound);
    EXPECT_TRUE(later.succeeded());
    EXPECT_EQ(source->reads(A), 3);
}

TEST_F(SchedulerTest, VisiblePhotoStaysDuringExports)
{
    start(0);
    load(A);
    for (const model::PhotoId & photo : {B, C, B})
    {
        ImageAnswer answer;
        renderer->render(request(photo, {60, 40}, Priority::Export), answer.done());
        ASSERT_TRUE(answer.succeeded());
    }
    load(A);
    EXPECT_EQ(source->reads(A), 1);
    EXPECT_EQ(gpu.most_photos, 2);
    EXPECT_EQ(gpu.photos, 1);
    load(B);
    EXPECT_EQ(gpu.photos, 1);
}

TEST_F(SchedulerTest, ExportTakesTheRoomOfTheVisiblePhotoWhenNobodyUsesItAnyMore)
{
    const auto pause = 200ms;
    start(PHOTO_BYTES * 10, {[this] { return PHOTO_BYTES * 3 / 2 - uint64_t(gpu.photos) * PHOTO_BYTES; }, pause});
    load(A);
    const auto loaded = std::chrono::steady_clock::now();
    ImageAnswer exported;
    renderer->render(request(B, {60, 40}, Priority::Export), exported.done());
    ASSERT_TRUE(exported.succeeded());
    EXPECT_GE(std::chrono::steady_clock::now() - loaded, pause / 2);
    load(A);
    EXPECT_EQ(source->reads(A), 2);
    EXPECT_EQ(gpu.most_photos, 1);
}

TEST_F(SchedulerTest, WithTooLittleMemoryThePhotoIsShownWithoutDetailButNotExported)
{
    std::atomic<uint64_t> spare = PHOTO_BYTES * 3;
    start(PHOTO_BYTES * 10, {[&] { return spare.load(); }, 0ms});
    gpu.has_detail_work = true;
    gpu.bytes_for_detail = PHOTO_BYTES * 4;
    ImageAnswer shown, exported, too_large, later;
    renderer->render(withDetail(request(A)), shown.done());
    ASSERT_TRUE(shown.succeeded());
    EXPECT_TRUE(shown.get()->detail_skipped);
    renderer->render(withDetail(request(A, {60, 40}, Priority::Export)), exported.done());
    EXPECT_EQ(exported.error(), ErrorCode::OutOfMemory);
    spare = PHOTO_BYTES / 2;
    renderer->render(request(B, {60, 40}, Priority::Export), too_large.done());
    EXPECT_EQ(too_large.error(), ErrorCode::OutOfMemory);
    spare = PHOTO_BYTES * 5;
    renderer->render(withDetail(request(A, {60, 40}, Priority::Export)), later.done());
    ASSERT_TRUE(later.succeeded());
    EXPECT_FALSE(later.get()->detail_skipped);
}

TEST_F(SchedulerTest, OnlyExportsGoOnWhileNobodySeesTheWindow)
{
    start(0);
    load(A);
    renderer->pause(true);
    ImageAnswer visible, exported;
    renderer->render(request(A), visible.done());
    renderer->render(request(B, {60, 40}, Priority::Export), exported.done());
    ASSERT_TRUE(exported.succeeded());
    EXPECT_FALSE(visible.isThere(50ms));
    EXPECT_EQ(gpu.photos, 0);
    renderer->pause(false);
    EXPECT_TRUE(visible.succeeded());
    EXPECT_EQ(source->reads(A), 2);
}

TEST_F(SchedulerTest, ClosingCompletesEveryRequest)
{
    load(A);
    stopAt("render A 0");
    std::promise<void> read_b;
    source->block(B, read_b.get_future().share());
    ImageAnswer started, waiting, unread, from_completion;
    ColourAnswer colour;
    render::Scheduler * const scheduler = renderer.get();
    renderer->render(request(A, LARGE, Priority::Export), started.done());
    reached.acquire();
    renderer->render(request(A), waiting.done());
    renderer->render(request(B), [&, done = unread.done()](model::Result<model::RenderResult> result) {
        scheduler->render(request(A), from_completion.done());
        done(std::move(result));
    });
    renderer->probe(A, {0.5f, 0.5f}, 0.1f, colour.done());

    std::jthread closing([this] { renderer.reset(); });
    std::this_thread::sleep_for(50ms);
    gate.release();
    EXPECT_EQ(started.error(), ErrorCode::Cancelled);
    EXPECT_EQ(waiting.error(), ErrorCode::Cancelled);
    EXPECT_EQ(unread.error(), ErrorCode::Cancelled);
    EXPECT_EQ(from_completion.error(), ErrorCode::Cancelled);
    EXPECT_EQ(colour.error(), ErrorCode::Cancelled);
    read_b.set_value();
    closing.join();
    EXPECT_EQ(gpu.photos, 0);
}

TEST_F(SchedulerTest, ManyThreadsGetOneAnswerForEachRequest)
{
    const int THREADS = 4, REQUESTS = 300;
    std::atomic<int> calls = 0, good = 0, replaced = 0, failed = 0;
    std::atomic<int> steps = 0;
    gpu.on_step = [&](const std::string &) {
        if (++steps % 101 == 0)
            throw std::runtime_error("device lost");
    };
    {
        std::vector<std::jthread> threads;
        for (int thread = 0; thread < THREADS; ++thread)
        {
            threads.emplace_back([&, thread] {
                const std::vector<model::PhotoId> photos = {A, B, C};
                for (int i = 0; i < REQUESTS; ++i)
                {
                    if (i % 10 == 9)
                    {
                        renderer->probe(photos[i % 3], {0.5f, 0.5f}, 0.1f, [&](model::Result<Eigen::Vector3f> result) {
                            ++calls;
                            ++(result ? good : failed);
                        });
                        continue;
                    }
                    auto next = request(photos[(i / 20) % 3], {60, 40}, Priority(i % 4));
                    if (i % 2 == 0)
                        next.view = model::ViewId(thread / 2);
                    renderer->render(next, [&](model::Result<model::RenderResult> result) {
                        ++calls;
                        ++(result ? good : result.error().code == ErrorCode::Replaced ? replaced : failed);
                    });
                }
            });
        }
    }
    renderer.reset();
    EXPECT_EQ(calls, THREADS * REQUESTS);
    EXPECT_EQ(good + replaced + failed, THREADS * REQUESTS);
    EXPECT_EQ(gpu.photos, 0);
}
