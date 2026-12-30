#include <SDL3/SDL_main.h>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <SDL3/SDL.h>
#include <app/start.h>
#include <common/program.h>
#include <common/start_log.h>
#include <log/log.h>
#include <photo_access.h>
#include <picked/camera_places.h>
#include <picked/picked_files.h>
#include <render/gpu_renderer.h>
#include <system/system.h>

namespace fs = std::filesystem;

namespace
{
constexpr const char * SHARED_STORAGE = "/storage/emulated/0";
constexpr const char * TEST_PHOTOS = "Phausis-test/photos";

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

bool hasLastFolder()
{
    return common::SettingsStore(common::defaultSettingsFile()).now().gallery.last_folder.has_value();
}
}

int main(int count, char ** arguments)
{
    useFolders(SDL_GetAndroidInternalStoragePath());
    desktop::StartOptions options;
    options.files = std::make_shared<picked::PickedFiles>();
    options.places = picked::cameraPlaces();
    options.offers_report = true;
    options.report_folder = fs::path(SHARED_STORAGE) / "Download";
    options.fits_scale = true;
    options.is_touch_device = true;
    common::startLog("tablet");
    for (int i = 1; i < count; ++i)
        if (!desktop::readOption(options, arguments[i]))
            logging::warning("Unknown option: {}", arguments[i]);
    if (const auto folder = android_app::askForPhotos())
        options.path = folder;
    if (const fs::path photos = fs::path(SHARED_STORAGE) / TEST_PHOTOS;
        !options.path && !hasLastFolder() && options.files->isFolder(photos))
        options.path = photos;
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    const int result = desktop::runDesktop(std::move(options), [](desktop::gpu::Graphics & graphics, auto photos) {
        return std::make_shared<render::GpuRenderer>(std::move(photos),
            render::RendererOptions{.display = graphics.display(),
                .spare_memory = [] { return desktop::system::spareMemory().value_or(std::numeric_limits<uint64_t>::max()); },
                .log = [](const std::string & note) { logging::info("{}", note); }});
    });
    logging::finish();
    return result;
}
