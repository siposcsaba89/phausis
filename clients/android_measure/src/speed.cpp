#include <speed.h>

#include <cmath>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef __ANDROID__
#include <android/thermal.h>
#endif
#include <common/program.h>
#include <core/document.h>
#include <core/file_saver.h>
#include <core/file_system.h>
#include <model/program_name.h>
#include <napalm_gpu.h>
#include <rawio/user_look_files.h>
#include <render/gpu_renderer.h>
#include <render/lens_measurement.h>
#include <report.h>
#include <strips.h>
#include <window_images.h>

namespace fs = std::filesystem;

namespace measure
{
namespace
{
const model::Size SCREEN{3200, 2136};
const int SEVERE = 3;

template <typename T>
T need(model::Result<T> result)
{
    if (!result)
        throw std::runtime_error(result.error().message);
    return std::move(*result);
}

fs::path kernelCache()
{
    return napalm::userCacheFolder() / model::PROGRAM_NAME / "kernels";
}

void dropFromMemory([[maybe_unused]] const fs::path & file)
{
#ifndef _WIN32
    if (const int handle = ::open(file.c_str(), O_RDONLY); handle >= 0)
    {
        ::posix_fadvise(handle, 0, 0, POSIX_FADV_DONTNEED);
        ::close(handle);
    }
#endif
}

model::Size fitting(model::Size photo, double scale)
{
    const double factor = std::min({1.0, SCREEN.width * scale / photo.width, SCREEN.height * scale / photo.height});
    return {int32_t(std::lround(photo.width * factor)), int32_t(std::lround(photo.height * factor))};
}

class OpenPhoto
{
public:
    OpenPhoto(model::PhotoSource & source, const fs::path & file)
    {
        static const auto disk = std::make_shared<core::DiskFileSystem>();
        static const auto profiles = std::make_shared<rawio::UserLookFiles>(common::programFolder() / "profiles",
            fs::temp_directory_path() / "looks", core::opener(disk), core::saver(disk), [](const fs::path &) { return model::Result<void>(); });
        m_document = need(core::Document::create({file}, need(source.readInfo({file})), profiles->store()));
    }

    const core::Document & document() const { return *m_document; }

    model::RenderRequest request(std::shared_ptr<const model::EditState> state, double scale = 1.0) const
    {
        model::RenderRequest request = m_document->renderRequest(std::move(state));
        request.output_size = fitting(m_document->imageSize(), scale);
        request.view = model::ViewId(1);
        request.for_window = true;
        return request;
    }
private:
    std::unique_ptr<core::Document> m_document;
};

class Viewer
{
public:
    Viewer() : m_source(common::openPhotoFiles(std::make_shared<core::DiskFileSystem>())),
        m_renderer(m_source, {.display = m_images, .log = [](const std::string & note) { report("note: {}", note); }})
    {
    }

    model::PhotoSource & source() { return *m_source; }
    render::GpuRenderer & renderer() { return m_renderer; }

    model::RenderResult show(model::RenderRequest request)
    {
        std::promise<model::Result<model::RenderResult>> promise;
        auto answer = promise.get_future();
        m_renderer.render(std::move(request), [&](model::Result<model::RenderResult> result) { promise.set_value(std::move(result)); });
        return need(answer.get());
    }
private:
    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<WindowImages> m_images = std::make_shared<WindowImages>();
    render::GpuRenderer m_renderer;
};

std::string describe(const model::PhotoInfo & info)
{
    const color::Rect2i & area = info.sensor.linearization.active_area;
    return std::format("{} {} x {}", info.metadata.model, area.w, area.h);
}

void openInStages(int repeats, const fs::path & file)
{
    const auto source = common::openPhotoFiles(std::make_shared<core::DiskFileSystem>());
    common::readLensData();
    WindowImages images;
    Stopwatch start;
    render::NapalmGpu gpu({.cache_folder = kernelCache(), .vulkan_device = &images.device()});
    report("  graphics context {:.1f}", start.lap());
    Series info_times, data, fringes, load, first, detail, second, uncounted, whole;
    for (int i = 0; i < repeats; ++i)
    {
        dropFromMemory(file);
        Stopwatch watch;
        model::PhotoInfo info = need(source->readInfo({file}));
        info_times.add(watch.lap());
        std::vector<std::byte> samples = need(source->readSensorData({file}));
        data.add(watch.lap());
        render::measureLens(info, samples);
        fringes.add(watch.lap());
        const auto photo = gpu.load(info, samples, true);
        load.add(watch.lap());

        const OpenPhoto opened(*source, file);
        const model::RenderRequest request = opened.request(opened.document().state());
        const render::RenderSetup setup = render::prepareRender(request, info);
        const auto image = images.take(setup.output_size);
        const auto draw = [&](bool counts = true, bool in_one_piece = false) {
            const render::StripPlanner planner;
            for (int32_t row = 0; row < setup.output_size.height;)
            {
                const render::Strip strip = in_one_piece ? render::Strip{0, setup.output_size.height} :
                    planner.next(setup.output_size, row, true);
                render::StripStatistics statistics;
                gpu.render(*photo, setup, strip, *image, counts ? &statistics : nullptr);
                row += strip.rows;
            }
        };
        watch.lap();
        draw();
        first.add(watch.lap());
        const render::DetailSettings settings = render::detailSettings(request.state->detail);
        bool possible = true;
        while (possible && !gpu.hasDetail(*photo, settings))
            possible = gpu.improveDetail(*photo, settings, nullptr);
        detail.add(watch.lap());
        if (!possible)
            report("  the memory was too small for the detail work");
        draw();
        second.add(watch.lap());
        draw(false);
        uncounted.add(watch.lap());
        draw(false, true);
        whole.add(watch.lap());
        if (i == 0)
            report("  first in this program: info {}, sensor data {}, fringes {}, load {}, picture {}, detail {}, finished picture {}",
                info_times.text(), data.text(), fringes.text(), load.text(), first.text(), detail.text(), second.text());
    }
    report("  information       {}", info_times.text());
    report("  sensor data       {}", data.text());
    report("  colour fringes    {}", fringes.text());
    report("  copy and demosaic {}", load.text());
    report("  first picture     {}", first.text());
    report("  detail            {}", detail.text());
    report("  finished picture  {}", second.text());
    report("  without histogram {}", uncounted.text());
    report("  and in one piece  {}", whole.text());
}

void openWithRenderer(int repeats, const fs::path & file)
{
    common::readLensData();
    Viewer viewer;
    Series first, finished;
    for (int i = 0; i < repeats; ++i)
    {
        viewer.renderer().forget({file});
        dropFromMemory(file);
        Stopwatch watch;
        const OpenPhoto opened(viewer.source(), file);
        model::RenderRequest request = opened.request(opened.document().state());
        request.may_be_unfinished = true;
        const model::RenderResult early = viewer.show(request);
        const double until_first = watch.lap();
        request.may_be_unfinished = false;
        const model::RenderResult late = viewer.show(request);
        const double until_finished = until_first + watch.lap();
        first.add(until_first);
        finished.add(until_finished);
        if (i == 0)
            report("  the first photo of this program: first picture {:.0f}, finished {:.0f}, early one finished: {}, detail skipped: {}",
                until_first, until_finished, early.finished, late.detail_skipped);
    }
    report("  until the first picture    {}", first.text());
    report("  until the finished picture {}", finished.text());
}

/// With everything that costs time, as the last step of an edit.
model::EditState manySettings(const core::Document & document)
{
    model::EditState state = *document.state();
    state.tone = {.exposure = 0.3f, .contrast = 20.0f, .highlights = -40.0f, .shadows = 40.0f, .whites = 10.0f, .blacks = -10.0f,
        .curve = {{{0.0f, 0.0f}, {0.25f, 0.2f}, {0.75f, 0.8f}, {1.0f, 1.0f}}}};
    state.colour.vibrance = 15.0f;
    return state;
}

class Pace
{
public:
    explicit Pace(double ms) : m_step(ms) {}

    void wait()
    {
        if (m_step.count() <= 0)
            return;
        m_next = std::max(m_next + std::chrono::duration_cast<std::chrono::steady_clock::duration>(m_step), std::chrono::steady_clock::now());
        std::this_thread::sleep_until(m_next);
    }
private:
    std::chrono::duration<double, std::milli> m_step;
    std::chrono::steady_clock::time_point m_next = std::chrono::steady_clock::now();
};

struct Heat
{
    int status = 0;
    float headroom = 0.0f; /// 1 is where the system slows down severely
};

Heat heat()
{
#ifdef __ANDROID__
    static AThermalManager * manager = AThermal_acquireManager();
    return {AThermal_getCurrentThermalStatus(manager), AThermal_getThermalHeadroom(manager, 0)};
#else
    return {};
#endif
}
}

void open(int repeats, const Files & photos)
{
    for (const fs::path & file : photos)
    {
        report("open {}, {}", core::toUtf8(file), describe(need(common::openPhotoFiles(std::make_shared<core::DiskFileSystem>())->readInfo({file}))));
        openWithRenderer(repeats, file);
        openInStages(repeats, file);
    }
}

void copy(int repeats, const Files & photos)
{
    const WindowImages images;
    const std::unique_ptr<napalm::Context, void (*)(napalm::Context *)> context(
        napalm::createContext("Vulkan", {.cache_folder = {}, .vulkan_device = &images.device()}), napalm::destroyContext);
    for (const fs::path & file : photos)
    {
        const auto source = common::openPhotoFiles(std::make_shared<core::DiskFileSystem>());
        const model::PhotoInfo info = need(source->readInfo({file}));
        const std::vector<std::byte> samples = need(source->readSensorData({file}));
        const model::Size size = info.sensor.size;
        Series reserving, copying, freeing;
        for (int i = 0; i < repeats; ++i)
        {
            Stopwatch watch;
            std::unique_ptr<napalm::Img> image(context->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_UNORM_INT16), napalm::ImgRegion(size.width, size.height)));
            context->finish(0);
            reserving.add(watch.lap());
            image->write(samples.data());
            context->finish(0);
            copying.add(watch.lap());
            image.reset();
            freeing.add(watch.lap());
        }
        report("copy {}, {}, {:.0f} MB", core::toUtf8(file), describe(info), double(samples.size()) / 1e6);
        report("  reserving the image {}", reserving.text());
        report("  copying             {}", copying.text());
        report("  giving it back      {}", freeing.text());
    }
}

void slider(int count, double scale, double pace, const fs::path & file)
{
    Viewer viewer;
    const OpenPhoto photo(viewer.source(), file);
    const model::EditState start = manySettings(photo.document());
    const auto stateOf = [](model::EditState state) { return std::make_shared<const model::EditState>(std::move(state)); };
    const model::RenderRequest plain = photo.request(stateOf(start), scale);
    viewer.show(plain);
    report("slider {}, {}, picture {} x {}, profile {}, camera look: {}, pace {} ms", core::toUtf8(file), describe(photo.document().info()),
        plain.output_size.width, plain.output_size.height, plain.profile->name, bool(plain.profile->look), pace);
    const auto run = [&](const char * name, const auto & change, std::optional<model::Rect> region = {}) {
        Series times;
        int above_60_hz = 0, above_120_hz = 0;
        Pace waiting(pace);
        for (int i = -5; i < count; ++i)
        {
            model::EditState state = start;
            change(state, float(i % 100) / 100.0f);
            model::RenderRequest request = photo.request(stateOf(std::move(state)), scale);
            if (region)
                request.region = *region;
            waiting.wait();
            Stopwatch watch;
            viewer.show(std::move(request));
            const double time = watch.lap();
            if (i < 0)
                continue;
            times.add(time);
            above_60_hz += time > 1000.0 / 60;
            above_120_hz += time > 1000.0 / 120;
        }
        report("  {:<22} {}, above 16.7 ms: {}, above 8.3 ms: {}", name, times.text(), above_60_hz, above_120_hz);
    };
    run("exposure", [](model::EditState & state, float share) { state.tone.exposure = share; });
    run("shadows", [](model::EditState & state, float share) { state.tone.shadows = share * 100.0f; });
    run("curve", [](model::EditState & state, float share) { state.tone.curve.points[1].y() = 0.1f + 0.2f * share; });
    run("temperature", [](model::EditState & state, float share) {
        state.white_balance.custom.emplace(5000.0f + 1000.0f * share, 0.0f);
    });
    run("only exposure", [&](model::EditState & state, float share) {
        state = *photo.document().state();
        state.tone.exposure = share;
    });
    const model::Size whole = photo.document().imageSize();
    const float width = float(plain.output_size.width) / float(whole.width), height = float(plain.output_size.height) / float(whole.height);
    run("exposure at 100 %", [](model::EditState & state, float share) { state.tone.exposure = share; },
        model::Rect{(1.0f - width) / 2, (1.0f - height) / 2, width, height});
}

void steady(double minutes, double pace, const fs::path & file)
{
    Viewer viewer;
    const OpenPhoto photo(viewer.source(), file);
    const model::EditState start = manySettings(photo.document());
    viewer.show(photo.request(std::make_shared<const model::EditState>(start)));
    report("steady {:.1f} minutes, {}, pace {} ms", minutes, describe(photo.document().info()), pace);
    Pace waiting(pace);
    const auto begin = std::chrono::steady_clock::now();
    const auto end = begin + std::chrono::duration<double, std::ratio<60>>(minutes);
    for (auto next = begin; std::chrono::steady_clock::now() < end;)
    {
        next += std::chrono::seconds(15);
        Series times;
        for (int i = 0; std::chrono::steady_clock::now() < next; ++i)
        {
            auto state = std::make_shared<model::EditState>(start);
            state->tone.exposure = float(i % 100) / 100.0f;
            const model::RenderRequest request = photo.request(state);
            waiting.wait();
            Stopwatch watch;
            viewer.show(request);
            times.add(watch.lap());
        }
        const Heat now = heat();
        report("  {:4.0f} s: {}, thermal status {}, headroom {:.2f}", std::chrono::duration<double>(next - begin).count(), times.text(),
            now.status, now.headroom);
        if (now.status >= SEVERE)
        {
            report("  ended early because the tablet is severely warm");
            return;
        }
    }
}

void hold(double seconds, const Files & photos)
{
    Viewer viewer;
    for (const fs::path & file : photos)
    {
        const OpenPhoto photo(viewer.source(), file);
        const model::RenderResult result = viewer.show(photo.request(std::make_shared<const model::EditState>(manySettings(photo.document()))));
        report("hold {}, {}, detail skipped: {}", core::toUtf8(file), describe(photo.document().info()), result.detail_skipped);
        std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
    }
    report("hold ended");
}

void images()
{
    const WindowImages window;
    const napalm::DeviceInfo device = napalm::vulkan::describeDevice(window.device().physical);
    report("{}, driver {}, {:.0f} MB, shared with the processor: {}, borrows memory: {}", device.name, device.driver_version,
        double(device.global_memory) / 1e6, device.shares_memory_with_cpu, window.device().borrows_memory);
    const std::unique_ptr<napalm::Context, void (*)(napalm::Context *)> context(
        napalm::createContext("Vulkan", {.cache_folder = {}, .vulkan_device = &window.device()}), napalm::destroyContext);
    for (const model::Size size : {model::Size{11664, 8750}, {13400, 10000}, {14208, 10656}, {16384, 12288}})
    {
        std::string result = "works";
        try
        {
            const std::unique_ptr<napalm::Img> image(context->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16), napalm::ImgRegion(size.width, size.height)));
            context->finish(0);
            const std::vector<uint16_t> pixel(4, 12345);
            image->write(pixel.data(), napalm::ImgRegion(size.width - 1, size.height - 1, 0), napalm::ImgRegion(1, 1));
            std::vector<uint16_t> back(4);
            image->read(back.data(), napalm::ImgRegion(size.width - 1, size.height - 1, 0), napalm::ImgRegion(1, 1));
            if (back != pixel)
                result = "holds wrong values";
        }
        catch (const std::exception & error)
        {
            result = error.what();
        }
        report("  image of {} x {}, {:.0f} million pixels, {:.0f} MiB: {}", size.width, size.height, size.width * size.height / 1e6,
            size_t(size.width) * size.height * 8 / 1048576.0, result);
    }
}
}
