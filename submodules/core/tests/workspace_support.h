#pragma once

#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <core/commands.h>
#include <core/workspace.h>
#include "file_support.h"

using core::CommandResult;
using core::EventType;
using namespace std::chrono_literals;

class FakeSource : public model::PhotoSource
{
public:
    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override
    {
        const std::lock_guard lock(mutex);
        ++reads[photo];
        if (throws)
            throw std::runtime_error("decoder");
        const auto it = photos.find(photo);
        if (it == photos.end())
            return std::unexpected(model::Error{ErrorCode::NotFound, "no such photo"});
        return it->second;
    }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override
    {
        return std::unexpected(model::Error{ErrorCode::Unsupported, "not needed"});
    }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override
    {
        return std::unexpected(model::Error{ErrorCode::Unsupported, "not needed"});
    }

    std::mutex mutex;
    std::map<model::PhotoId, model::PhotoInfo> photos;
    std::map<model::PhotoId, int> reads;
    bool throws = false;
};

class WaitingRenderer : public model::Renderer
{
public:
    struct Probe
    {
        model::PhotoId photo;
        model::Point point;
        ProbeDone done;
    };

    void render(model::RenderRequest, RenderDone done) override
    {
        done(model::RenderResult{});
    }
    void probe(const model::PhotoId & photo, model::Point point, float, ProbeDone done) override
    {
        probes.push_back({photo, point, std::move(done)});
    }

    std::vector<Probe> probes;
};

/// Runs the work when the test asks for it, in any order.
class ManualWorkers : public core::Workers
{
public:
    void run(core::WorkKind, std::function<void()> work) override
    {
        waiting.push_back(std::move(work));
    }
    void runOne(size_t index = 0)
    {
        const auto work = std::move(waiting.at(index));
        waiting.erase(waiting.begin() + index);
        work();
    }

    std::deque<std::function<void()>> waiting;
};

struct Outcome
{
    int calls = 0;
    std::optional<model::Result<CommandResult>> result;

    core::CommandDone done()
    {
        return [this](model::Result<CommandResult> r) {
            ++calls;
            result = std::move(r);
        };
    }
    bool succeeded() const
    {
        return calls == 1 && result->has_value();
    }
    ErrorCode error() const
    {
        return result.value().error().code;
    }
};

class WorkspaceTest : public testing::Test
{
protected:
    WorkspaceTest()
    {
        for (const model::PhotoId & photo : {A, B, C})
            addPhoto(photo);
        start();
    }

    void addPhoto(const model::PhotoId & photo, model::PhotoInfo info = photoInfo())
    {
        source->photos[photo] = std::move(info);
        files->files[photo.path] = "pixels of " + core::toUtf8(photo.path);
    }

    core::Services services()
    {
        core::Services result;
        result.source = source;
        result.renderer = renderer;
        result.files = std::make_shared<core::EditFiles>(files, FALLBACK);
        result.workers = workers;
        result.profiles = store();
        result.now = [this] { return now; };
        return result;
    }

    void start(core::WorkspaceSettings settings = {})
    {
        workers->waiting.clear();
        workspace.reset();
        workspace = std::make_unique<core::Workspace>(services(), settings);
        workspace->subscribe([this](const core::Event & event) { events.push_back(event); });
    }

    /// Runs everything that does not wait for the clock or the renderer.
    void settle()
    {
        workspace->runPending();
        while (!workers->waiting.empty())
        {
            workers->runOne();
            workspace->runPending();
        }
    }

    void waitForSave()
    {
        settle();
        now += 1s;
        settle();
    }

    const core::Document & loaded(const model::PhotoId & photo)
    {
        core::load(*workspace, photo, nullptr);
        settle();
        return *workspace->find(photo);
    }

    void setExposure(const model::PhotoId & photo, float exposure, core::CommandDone done = nullptr)
    {
        core::apply(*workspace, photo, {{{param::exposure, exposure}}}, "Exposure", Actor::User, std::move(done));
    }

    int count(EventType type) const
    {
        return static_cast<int>(std::ranges::count(events, type, &core::Event::type));
    }

    std::shared_ptr<FakeSource> source = std::make_shared<FakeSource>();
    std::shared_ptr<FakeFiles> files = std::make_shared<FakeFiles>();
    std::shared_ptr<WaitingRenderer> renderer = std::make_shared<WaitingRenderer>();
    std::shared_ptr<ManualWorkers> workers = std::make_shared<ManualWorkers>();
    core::Time now{};
    std::vector<core::Event> events;
    std::unique_ptr<core::Workspace> workspace;
};
