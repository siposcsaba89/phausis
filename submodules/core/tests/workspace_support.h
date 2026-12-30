#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <optional>
#include <string>
#include <vector>
#include <core/commands.h>
#include <core/presets.h>
#include <core/workspace.h>
#include "file_support.h"
#include "look_support.h"

using core::CommandResult;
using core::EventType;
using namespace std::chrono_literals;

const fs::path PRESETS = testPath("D:/data/presets");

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
        const auto metadata = it == photos.end() && metadata_of ? metadata_of(photo.path) : std::nullopt;
        if (metadata)
        {
            model::PhotoInfo info = photoInfo();
            info.metadata = *metadata;
            return info;
        }
        if (it == photos.end())
            return std::unexpected(model::Error{ErrorCode::NotFound, "no such photo"});
        return it->second;
    }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override
    {
        return std::unexpected(model::Error{ErrorCode::Unsupported, "not needed"});
    }
    model::Result<model::Image> readPreview(const model::PhotoId & photo, int32_t) override
    {
        const std::lock_guard lock(mutex);
        if (const auto it = pictures.find(photo); it != pictures.end())
            return it->second;
        return std::unexpected(model::Error{ErrorCode::Unsupported, "not needed"});
    }
    model::Result<model::JpegInfo> readJpegInfo(const fs::path & jpeg) override
    {
        const std::lock_guard lock(mutex);
        const auto it = jpegs.find(jpeg);
        const auto metadata = it == jpegs.end() && metadata_of ? metadata_of(jpeg) : std::nullopt;
        if (metadata)
            return model::JpegInfo{*metadata};
        if (it == jpegs.end())
            return std::unexpected(model::Error{ErrorCode::Corrupt, "no such JPEG"});
        return it->second;
    }

    model::Result<model::StoredThumbnail> readThumbnail(const fs::path & file, bool) override
    {
        return readPreview({file}, 0).transform([](model::Image && image) { return model::StoredThumbnail{std::move(image)}; });
    }
    model::Result<model::StoredThumbnail> decodeThumbnail(std::span<const std::byte> jpeg) override
    {
        return model::StoredThumbnail{{{int32_t(jpeg.size()), 1}, model::OutputFormat::Rgb8, {}}};
    }

    std::mutex mutex;
    std::map<model::PhotoId, model::PhotoInfo> photos;
    std::map<fs::path, model::JpegInfo> jpegs;
    std::map<model::PhotoId, model::Image> pictures;
    std::map<model::PhotoId, int> reads;
    std::function<std::optional<model::Metadata>(const fs::path &)> metadata_of; /// for files that are not in the lists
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

    void render(model::RenderRequest request, RenderDone done) override
    {
        model::RenderResult result;
        result.image.size = request.output_size;
        result.image.format = request.format;
        if (request.priority == model::Priority::VisiblePreview)
            result.statistics = {{}, 0.25f};
        requests.push_back(std::move(request));
        done(std::move(result));
    }
    void probe(const model::PhotoId & photo, model::Point point, float, ProbeDone done) override
    {
        probes.push_back({photo, point, std::move(done)});
    }

    /// The answer comes at once, with sources to the right.
    void chooseSources(const model::PhotoId &, model::Spots spots, std::vector<size_t> chosen, model::Priority, SpotsDone done) override
    {
        for (const size_t index : chosen)
            spots[index].source = {spots[index].centre.x + SOURCE_DISTANCE, spots[index].centre.y};
        searched += chosen.size();
        done(std::move(spots));
    }
    bool hasLittleMemory() const override
    {
        return has_little_memory;
    }

    bool has_little_memory = true;
    static constexpr float SOURCE_DISTANCE = 0.0625f;
    size_t searched = 0;
    std::vector<Probe> probes;
    std::vector<model::RenderRequest> requests;
};

/// The content of its files is the size of the image and the quality.
class FakeWriter : public model::ImageWriter
{
public:
    explicit FakeWriter(std::shared_ptr<core::FileSystem> files) : m_files(std::move(files)) {}

    model::Result<std::vector<std::byte>> encodeJpeg(const model::Image & image,
        const model::JpegOptions & options) override
    {
        ++images;
        const std::string text = describe(image, options);
        const std::byte * bytes = reinterpret_cast<const std::byte *>(text.data());
        return std::vector(bytes, bytes + text.size());
    }
    model::Result<void> writeJpeg(const model::Image & image, const fs::path & file, const model::JpegOptions & options,
        model::ExistingFile existing) override
    {
        ++images;
        if (existing == model::ExistingFile::Keep && m_files->exists(file))
            return std::unexpected(model::Error{ErrorCode::AlreadyExists, "exists"});
        return m_files->write(file, describe(image, options));
    }
    model::Result<void> writeTiff(const model::Image & image, const fs::path & file, const model::TiffOptions & options,
        model::ExistingFile) override
    {
        ++images;
        return m_files->write(file, std::format("{}x{} {}{}", image.size.width, image.size.height,
            image.format == model::OutputFormat::Rgb16 ? "16 bits" : "8 bits",
            options.colours == color::OutputSpace::Srgb && options.metadata ? " sRGB, metadata" :
                options.colours == color::OutputSpace::DisplayP3 ? " Display P3" : ""));
    }

    std::atomic<int> images = 0;
private:
    static std::string describe(const model::Image & image, const model::JpegOptions & options)
    {
        return std::to_string(image.size.width) + "x" + std::to_string(image.size.height) + " q" +
            std::to_string(options.quality);
    }

    std::shared_ptr<core::FileSystem> m_files;
};

class FakeImportedStore : public core::ImportedStore
{
public:
    model::Result<std::vector<core::ImportedFile>> find(uint64_t size) override
    {
        const std::lock_guard lock(mutex);
        std::vector<core::ImportedFile> result;
        std::ranges::copy_if(entries, std::back_inserter(result), [&](const auto & entry) { return entry.size == size; });
        return result;
    }
    model::Result<size_t> count() override
    {
        const std::lock_guard lock(mutex);
        return entries.size();
    }
    model::Result<size_t> add(std::span<const core::ImportedFile> files) override
    {
        const std::lock_guard lock(mutex);
        if (is_broken)
            return std::unexpected(model::Error{ErrorCode::IoFailure, "fake"});
        entries.insert(entries.end(), files.begin(), files.end());
        return files.size();
    }
    model::Result<size_t> removeMarked(std::span<const core::ImportedFile> files) override
    {
        const std::lock_guard lock(mutex);
        return std::erase_if(entries, [&](const core::ImportedFile & entry) {
            return entry.origin == core::ImportOrigin::Marked && std::ranges::contains(files, entry);
        });
    }

    std::mutex mutex;
    std::vector<core::ImportedFile> entries;
    std::atomic<bool> is_broken = false;
};

class FakeAnalysis : public model::Analysis
{
public:
    model::Result<model::PhotoFacts> analyse(const model::PhotoId &) override
    {
        return model::PhotoFacts{Eigen::Vector3f(0.5f, 1.0f, 0.6f), 20.0f};
    }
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
        result.writer = writer;
        result.exports = std::make_shared<core::ExportFiles>(files, EXPORT_LIST);
        result.analysis = std::make_shared<FakeAnalysis>();
        result.disk = files;
        result.imported = imported;
        result.places = places;
        result.looks = looks;
        result.look_fitter = fitter;
        result.presets = std::make_shared<core::PresetFiles>(files, PRESETS);
        result.start_thread = [this](std::function<void()> work) { workers->run(core::WorkKind::Load, std::move(work)); };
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
        core::apply(*workspace, photo, {{{param::exposure, exposure}}}, param::exposure, Actor::User, std::move(done));
    }

    int count(EventType type) const
    {
        return static_cast<int>(std::ranges::count(events, type, &core::Event::type));
    }

    std::shared_ptr<FakeSource> source = std::make_shared<FakeSource>();
    std::shared_ptr<FakeFiles> files = std::make_shared<FakeFiles>();
    std::shared_ptr<FakeWriter> writer = std::make_shared<FakeWriter>(files);
    std::shared_ptr<FakeImportedStore> imported = std::make_shared<FakeImportedStore>();
    std::shared_ptr<core::ImportPlaces> places;
    std::shared_ptr<FakeLooks> looks = std::make_shared<FakeLooks>();
    std::shared_ptr<FakeFitter> fitter = std::make_shared<FakeFitter>();
    std::shared_ptr<WaitingRenderer> renderer = std::make_shared<WaitingRenderer>();
    std::shared_ptr<ManualWorkers> workers = std::make_shared<ManualWorkers>();
    core::Time now{};
    std::vector<core::Event> events;
    std::unique_ptr<core::Workspace> workspace;
};
