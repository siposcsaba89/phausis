#include <filesystem>
#include <SDL3/SDL_main.h>
#include <common/program.h>
#include <common/start_log.h>
#include <common/version.h>
#include <log/crash.h>
#include <log/log.h>
#include <render/gpu_renderer.h>
#include "app/start.h"
#include "system/system.h"

namespace
{
/// A store has updates of its own, so only the file of the installers counts.
std::optional<desktop::UpdateSource> updateSource()
{
#ifdef _WIN32
    const char * const platform = "windows";
#else
    const char * const platform = "linux";
#endif
    std::error_code ignored;
    if (!desktop::siteOf(PIXELLIGHT_UPDATE_ADDRESS) || !desktop::looksForUpdates(common::version()) ||
        !std::filesystem::exists(common::programFolder() / "installed-files.txt", ignored))
        return std::nullopt;
    return desktop::UpdateSource{{std::string(common::version()), platform, PIXELLIGHT_UPDATE_ADDRESS}};
}
}

int main(int count, char ** arguments)
{
    if (const auto written = logging::writeCrashFile())
        return *written;
    desktop::system::useParentConsole();
    desktop::StartOptions options;
    options.offers_report = true;
    options.updates = updateSource();
    common::startLog("window");
    for (int i = 1; i < count; ++i)
        if (!desktop::readOption(options, arguments[i]))
            logging::warning("Unknown option: {}", arguments[i]);
    const int result = desktop::runDesktop(std::move(options), [](desktop::gpu::Graphics & graphics, auto photos) {
        return std::make_shared<render::GpuRenderer>(std::move(photos),
            render::RendererOptions{.display = graphics.display(),
                .log = [](const std::string & note) { logging::info("{}", note); }});
    });
    logging::finish();
    return result;
}
