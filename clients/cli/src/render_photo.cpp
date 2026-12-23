#include "render_photo.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <format>
#include <future>
#include <iostream>
#include <memory>
#include <core/commands.h>
#include <core/edit_files.h>
#include <core/workers.h>
#include <core/workspace.h>
#include <rawio/jpeg_files.h>
#include <rawio/photo_files.h>
#include <rawio/profile_files.h>
#include <render/gpu_renderer.h>

namespace cli
{
namespace
{
std::filesystem::path applicationData()
{
#ifdef _WIN32
    const wchar_t * folder = _wgetenv(L"LOCALAPPDATA");
#else
    const char * folder = std::getenv("XDG_DATA_HOME");
#endif
    return (folder ? std::filesystem::path(folder) : std::filesystem::temp_directory_path()) / "PixelLight" / "edits";
}

class Signal
{
public:
    void give()
    {
        m_given = true;
        m_given.notify_one();
    }
    void wait()
    {
        m_given.wait(false);
        m_given = false;
    }
private:
    std::atomic<bool> m_given = false;
};

model::Error withProfiles(model::Error error, const core::PhotoProfiles & profiles)
{
    error.message += "\nProfiles for this photo:";
    for (const color::ProfileInfo & info : profiles.list())
        error.message += std::format("\n  {}  ({})", color::toString(info.id), info.label);
    return error;
}

model::Result<model::RenderRequest> makeRequest(core::Workspace & workspace, const model::PhotoId & photo, const Options & options)
{
    const core::Document & document = *workspace.find(photo);
    auto session = workspace.begin(photo, "Command line", core::Actor::User);
    if (!session)
        return std::unexpected(session.error());
    for (const auto & [id, value] : options.settings)
    {
        if (const auto set = session->set(id, value); !set)
            return std::unexpected(id == model::ParamId::profile ? withProfiles(set.error(), document.profiles()) : set.error());
    }

    model::RenderRequest request = document.renderRequest(session->preview());
    const color::Rect2i & area = document.info().sensor.linearization.active_area;
    const int32_t width = options.width.value_or(area.w);
    request.output_size = {width, std::max(int32_t(std::lround(double(width) * area.h / area.w)), 1)};
    request.format = model::OutputFormat::Rgb8;
    request.priority = model::Priority::Export;
    return request;
}
}

model::Result<void> renderPhoto(const Options & options, const std::filesystem::path & default_profiles)
{
    std::error_code error;
    const model::PhotoId photo{std::filesystem::canonical(options.input, error)};
    if (error)
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "the photo was not found"});

    const std::filesystem::path profile_path = options.profiles.value_or(default_profiles);
    const rawio::ProfileFiles profiles = rawio::readProfileFiles({&profile_path, 1});
    for (const std::string & problem : profiles.problems)
        std::cerr << "Warning: " << problem << "\n";

    const auto source = std::make_shared<rawio::PhotoFiles>();
    const auto renderer = std::make_shared<render::GpuRenderer>(source);
    Signal signal;
    core::Workspace workspace({
        .source = source,
        .renderer = renderer,
        .files = std::make_shared<core::EditFiles>(std::make_shared<core::DiskFileSystem>(), applicationData()),
        .workers = std::make_shared<core::WorkerThreads>(1),
        .profiles = profiles.store,
        .wake = [&signal] { signal.give(); }});
    workspace.subscribe([](const core::Event & event) {
        if (!event.message.empty())
            std::cerr << "Warning: " << event.message << "\n";
    });

    std::optional<model::Result<core::CommandResult>> loaded;
    core::load(workspace, photo, [&](model::Result<core::CommandResult> result) { loaded = std::move(result); });
    workspace.runPending();
    while (!loaded)
    {
        signal.wait();
        workspace.runPending();
    }
    if (!*loaded)
        return std::unexpected(loaded->error());

    auto request = makeRequest(workspace, photo, options);
    if (!request)
        return std::unexpected(request.error());
    std::promise<model::Result<model::RenderResult>> promise;
    workspace.renderer().render(std::move(*request), [&](model::Result<model::RenderResult> result) { promise.set_value(std::move(result)); });
    const auto rendered = promise.get_future().get();
    if (!rendered)
        return std::unexpected(rendered.error());
    return rawio::JpegFiles().writeJpeg(rendered->image, options.output, {});
}
}
