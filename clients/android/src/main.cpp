#include <SDL3/SDL_main.h>
#include <cstdlib>
#include <filesystem>
#include <SDL3/SDL.h>
#include <app/start.h>
#include <common/program.h>
#include <common/start_log.h>
#include <file_access.h>
#include <log/log.h>
#include <render/gpu_renderer.h>

namespace fs = std::filesystem;

namespace
{
constexpr const char * SHARED_STORAGE = "/storage/emulated/0";
constexpr const char * TEST_PHOTOS = "PixelLight-test/photos";

void useFolders(const fs::path & storage)
{
    for (const auto & [name, place] : {std::pair("TMPDIR", "tmp"), {"HOME", "home"}, {"XDG_DATA_HOME", "data"},
             {"XDG_CACHE_HOME", "cache"}, {"XDG_CONFIG_HOME", "config"}})
    {
        std::error_code ignored;
        fs::create_directories(storage / place, ignored);
        ::setenv(name, (storage / place).c_str(), 1);
    }
    common::setProgramFolder(storage / "program");
}

/// The first finger is the left button of the mouse.
void useTouchAsMouse()
{
    SDL_SetHintWithPriority(SDL_HINT_TOUCH_MOUSE_EVENTS, "1", SDL_HINT_OVERRIDE);
    SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "80");
    for (const SDL_EventType type : {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_MOTION, SDL_EVENT_FINGER_CANCELED})
        SDL_SetEventEnabled(type, false);
}

bool hasLastFolder()
{
    return common::SettingsStore(common::defaultSettingsFile()).now().gallery.last_folder.has_value();
}
}

int main(int count, char ** arguments)
{
    useFolders(SDL_GetAndroidInternalStoragePath());
    desktop::StartOptions options;
    options.offers_report = true;
    options.report_folder = fs::path(SHARED_STORAGE) / "Download";
    options.fits_scale = true;
    common::startLog("tablet");
    for (int i = 1; i < count; ++i)
        if (!desktop::readOption(options, arguments[i]))
            logging::warning("Unknown option: {}", arguments[i]);
    android_app::askForFileAccess();
    std::error_code ignored;
    if (const fs::path photos = fs::path(SHARED_STORAGE) / TEST_PHOTOS;
        !options.path && !hasLastFolder() && fs::is_directory(photos, ignored))
        options.path = photos;
    useTouchAsMouse();
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    const int result = desktop::runDesktop(std::move(options), [](desktop::gpu::Graphics & graphics, auto photos) {
        return std::make_shared<render::GpuRenderer>(std::move(photos),
            render::RendererOptions{.display = graphics.display(),
                .log = [](const std::string & note) { logging::info("{}", note); }});
    });
    logging::finish();
    return result;
}
