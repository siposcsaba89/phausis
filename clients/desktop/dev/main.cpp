#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL_main.h>
#include <common/program.h>
#include <common/start_log.h>
#include <core/file_system.h>
#include <log/crash.h>
#include <log/log.h>
#include <render/gpu_renderer.h>
#include "app/resources.h"
#include "app/start.h"
#include "dev/crash_on_purpose.h"
#include "dev/preview_renderer.h"
#include "dev/script.h"
#include <dev/update_answers.h>
#include "simulated_camera.h"
#include "system/system.h"

namespace
{
using namespace desktop;

struct DevOptions
{
    StartOptions start;
    bool fake_renderer = false;
    int delay = 0;
    bool measure = false;
    bool compare = false;
    bool spots = false;
    bool gradients = false;
    bool browse = false;
    bool next = false;
    bool slider = false;
    bool large = false;
    bool side_by_side = false;
    dev::ShowPart show_only = nullptr; /// only these pictures
    std::optional<uint64_t> graphics_memory;
    bool gallery = false;
    bool report = false;
    std::shared_ptr<dev::UpdateAnswers> updates;
    std::optional<std::filesystem::path> backup;
    bool touch = false;
    std::optional<std::filesystem::path> touch_tour; /// for its pictures
    std::optional<std::string> chip; /// to choose in the settings
    dev::Part part;
    bool panel = false;
    bool panel_restarted = false; /// the second run, with the settings file of the first
    bool scroll = false;
    bool prepares = false; /// waits for the thumbnails out of sight before scrolling
    bool show_window = false;
    bool hide_window = false; /// also for the measurements, whose times then leave out the compositor
    std::optional<std::filesystem::path> checks;
    std::optional<std::filesystem::path> catalogue;
    std::optional<std::filesystem::path> folder; /// to measure
    std::optional<std::filesystem::path> previews; /// the same, of the photos of several cameras
    std::optional<std::filesystem::path> screenshots;
    std::optional<std::filesystem::path> manual_pictures;
    std::optional<std::filesystem::path> page_pictures;
    std::optional<std::filesystem::path> screen_colours;
    std::shared_ptr<ScreenColours> screen = std::make_shared<ScreenColours>("simulated screen"); /// instead of the real one
    bool convert_images = false;
};

DevOptions readOptions(int count, char ** arguments)
{
    DevOptions options;
    for (int i = 1; i < count; ++i)
    {
        const std::string_view argument = arguments[i];
        const char * next = i + 1 < count ? arguments[i + 1] : nullptr;
        if (argument == "--fake-renderer")
            options.fake_renderer = true;
        else if (argument == "--measure")
            options.measure = true;
        else if (argument == "--measure-comparison")
            options.compare = true;
        else if (argument == "--measure-spots")
            options.spots = true;
        else if (argument == "--check-gradients")
            options.gradients = true;
        else if (argument == "--only-gradients")
            options.show_only = dev::showGradients;
        else if (argument == "--measure-slider")
            options.slider = true;
        else if (argument == "--measure-large-view")
            options.large = true;
        else if (argument == "--only-large-view")
            options.show_only = dev::showLargeView;
        else if (argument == "--only-groups")
            options.show_only = dev::showBursts;
        else if (argument == "--only-side-by-side")
            options.show_only = dev::showSideBySide;
        else if (argument == "--measure-side-by-side")
            options.side_by_side = true;
        else if (next && argument == "--measure-previews")
            options.previews = fromUtf8(arguments[++i]);
        else if (argument == "--measure-next-photo")
            options.next = true;
        else if (argument == "--measure-browsing")
            options.browse = true;
        else if (argument == "--copy-pictures")
            options.start.graphics.shares_pictures = false;
        else if (next && argument == "--graphics-memory")
            options.graphics_memory = uint64_t(std::atoll(arguments[++i])) << 20;
        else if (argument == "--check-gallery")
            options.gallery = true;
        else if (next && argument == "--touch-tour")
            options.touch_tour = fullPath(arguments[++i]);
        else if (argument == "--check-touch")
            options.touch = true;
        else if (argument == "--check-updates")
        {
            options.updates = std::make_shared<dev::UpdateAnswers>();
            options.start.updates = dev::simulatedUpdates(options.updates);
        }
        else if (argument == "--check-report")
            options.report = true;
        else if (next && argument == "--check-backup")
            options.backup = fullPath(arguments[++i]);
        else if (next && argument == "--check-graphics-chip")
            options.chip = arguments[++i];
        else if (argument == "--check-panel")
            options.panel = true;
        else if (argument == "--check-panel-restarted")
            options.panel = options.panel_restarted = true;
        else if (argument == "--show-window")
            options.show_window = true;
        else if (argument == "--hide-window")
            options.hide_window = true;
        else if (argument == "--check-scrolling")
            options.scroll = true;
        else if (argument == "--prepared")
            options.prepares = true;
        else if (next && argument == "--cache")
            options.start.thumbnail_cache = fromUtf8(arguments[++i]);
        else if (next && argument == "--settings")
            options.start.settings_file = fromUtf8(arguments[++i]);
        else if (next && argument == "--measure-catalogue")
            options.catalogue = fromUtf8(arguments[++i]);
        else if (next && argument == "--measure-folder")
            options.folder = fromUtf8(arguments[++i]);
        else if (next && argument == "--catalogue")
            options.start.catalogue = fromUtf8(arguments[++i]);
        else if (next && argument == "--language")
            options.start.language = arguments[++i];
        else if (next && argument == "--part")
        {
            const std::string part = arguments[++i];
            const int first = std::atoi(part.c_str()), count = std::atoi(part.substr(part.find('/') + 1).c_str());
            if (first < 1 || first > count)
            {
                std::fprintf(stderr, "A part is written like 1/3\n");
                std::exit(1);
            }
            options.part = {size_t(first - 1), size_t(count)};
        }
        else if (next && argument == "--delay")
            options.delay = std::atoi(arguments[++i]);
        else if (next && argument == "--check")
            options.checks = fullPath(arguments[++i]);
        else if (next && argument == "--screenshots")
            options.screenshots = fullPath(arguments[++i]);
        else if (next && argument == "--manual-pictures")
            options.manual_pictures = fullPath(arguments[++i]);
        else if (next && argument == "--page-pictures")
            options.page_pictures = fullPath(arguments[++i]);
        else if (next && argument == "--check-screen-colours")
        {
            options.screen_colours = fullPath(arguments[++i]);
            if (!options.screen->primaries)
                options.screen->primaries = DISPLAY_P3;
            options.start.read_screen = [now = options.screen](SDL_Window *) { return *now; };
        }
        else if (next && argument == "--screen-primaries")
        {
            Primaries screen;
            if (std::sscanf(arguments[++i], "%f,%f,%f,%f,%f,%f,%f,%f", &screen.red.x, &screen.red.y, &screen.green.x, &screen.green.y,
                    &screen.blue.x, &screen.blue.y, &screen.white.x, &screen.white.y) != 8)
            {
                std::fprintf(stderr, "The primaries are 8 numbers with commas: red, green, blue, white\n");
                std::exit(1);
            }
            options.screen->primaries = screen;
            options.start.read_screen = [now = options.screen](SDL_Window *) { return *now; };
            options.convert_images = true;
        }
        else if (next && argument == "--scale")
            options.start.scale = float(std::atof(arguments[++i]));
        else if (next && argument == "--size")
        {
            const std::string size = arguments[++i];
            options.start.window = {std::atoi(size.c_str()), std::atoi(size.substr(size.find('x') + 1).c_str())};
        }
        else if (!readOption(options.start, argument))
            std::fprintf(stderr, "Unknown option: %s\n", arguments[i]);
    }
    return options;
}

int reportValidation(gpu::ValidationLog & log)
{
    const std::lock_guard lock(log.mutex);
    std::printf("Validation messages: %d\n", log.count);
    for (const std::string & message : log.messages)
        std::printf("  %s\n", message.c_str());
    return log.count == 0 ? 0 : 1;
}

int finished(int result)
{
    logging::finish();
    return result;
}

int runScript(DevOptions options, CreateRenderer create_renderer, dev::PreviewRenderer * test_renderer)
{
    const SdlSession sdl;
    options.start.only_input_from = dev::Script::DEVICE;
    options.start.focus = false;
    options.start.report_folder = core::applicationDataFolder() / "desktop";
    options.start.offers_report = options.report;
    std::error_code ignored;
    std::filesystem::create_directories(*options.start.report_folder, ignored);
    options.start.places = std::make_shared<SimulatedPlaces>();
    options.start.hidden = options.hide_window || (!options.show_window && !options.measure && !options.scroll);
    if (options.start.language.empty())
        options.start.language = Texts::ENGLISH;
    if (!options.start.catalogue)
    {
        options.start.catalogue = core::applicationDataFolder() / "catalogue of the checks.db";
        std::error_code ignored;
        for (const char * suffix : {"", "-wal", "-shm"})
            std::filesystem::remove(std::filesystem::path(*options.start.catalogue) += suffix, ignored);
    }
    if (!options.start.settings_file)
    {
        options.start.settings_file = core::applicationDataFolder() / "settings of the checks.json";
        std::error_code ignored;
        std::filesystem::remove(*options.start.settings_file, ignored);
    }
    auto created = Application::create(options.start, std::move(create_renderer));
    if (!created)
    {
        std::fprintf(stderr, "%s\n", created.error().message.c_str());
        return 1;
    }
    Application & application = **created;
    dev::Script script(application);
    application.graphics().screen().convertImages(options.convert_images);
    script.settle();
    int result = options.checks ? dev::runChecks(application, script, test_renderer, *options.checks) :
        options.catalogue ? dev::measureCatalogue(application, script, *options.catalogue) :
        options.folder ? dev::measureFolder(application, script, *options.folder) :
        options.panel ? dev::runPanelCheck(application, script, options.panel_restarted) :
        options.touch ? dev::runTouchChecks(application, script) :
        options.touch_tour ? dev::runTouchTour(application, script, *options.touch_tour, options.part) :
        options.report ? dev::runReportCheck(application, script) :
        options.updates ? dev::runUpdateCheck(application, script, *options.updates) :
        options.backup ? dev::runBackupCheck(application, script, *options.backup) :
        options.chip ? dev::runGraphicsChipCheck(application, script, *options.chip) :
        options.gallery ? dev::runGalleryChecks(application, script, options.part) :
        options.scroll ? dev::runScrollCheck(application, script, options.prepares) :
        options.measure ? dev::runMeasurements(application, script) :
        options.compare ? dev::measureComparison(application, script) :
        options.spots ? dev::measureSpots(application, script) :
        options.gradients ? dev::runGradientChecks(application, script) :
        options.slider ? dev::measureSlider(application, script) :
        options.browse ? dev::measureBrowsing(application, script) :
        options.next ? dev::measureNextPhoto(application, script) :
        options.large ? dev::measureLargeView(application, script) :
        options.side_by_side ? dev::measureSideBySide(application, script) :
        options.screen_colours ? dev::runScreenColourCheck(application, script, *options.screen, *options.screen_colours) :
        options.manual_pictures ? dev::takeManualPictures(application, script, *options.manual_pictures) :
        options.page_pictures ? dev::takePagePictures(application, script, *options.page_pictures) :
        dev::runScreenshots(application, script, *options.screenshots, options.show_only);
    const uint64_t start = SDL_GetTicks();
    const bool saved = application.close();
    std::printf("Closed after %llu ms, edits %s\n", static_cast<unsigned long long>(SDL_GetTicks() - start),
        saved ? "saved" : "NOT saved");
    const std::shared_ptr<gpu::ValidationLog> log = application.graphics().instance().log();
    const bool validating = application.graphics().instance().isValidating();
    created->reset();
    std::printf("Ended after %llu ms\n", static_cast<unsigned long long>(SDL_GetTicks() - start));
    if (validating)
        result |= reportValidation(*log);
    else if (options.start.graphics.validation)
    {
        std::printf("The validation layer is NOT running\n");
        result = 1;
    }
    std::fflush(stdout);
    return saved ? result : 1;
}
}

int main(int count, char ** arguments)
{
    if (const auto written = logging::writeCrashFile())
        return *written;
    system::useParentConsole();
    common::startLog("window", true);
    if (count == 3 && std::string_view(arguments[1]) == "--crash")
        dev::crashOnPurpose(arguments[2]);
    DevOptions options = readOptions(count, arguments);
    if (options.previews)
        return finished(dev::measurePreviews(*options.previews));
    CreateRenderer create_renderer = [&options](gpu::Graphics & graphics, auto photos) {
        return std::make_shared<render::GpuRenderer>(std::move(photos),
            render::RendererOptions{.display = graphics.display(),
                .graphics_memory = options.graphics_memory});
    };
    std::shared_ptr<dev::PreviewRenderer> test_renderer;
    if (options.fake_renderer)
    {
        options.start.badge = "TEST RENDERER";
        test_renderer = std::make_shared<dev::PreviewRenderer>(common::openPhotoFiles(options.start.files),
            std::chrono::milliseconds(options.delay));
        create_renderer = [test_renderer](gpu::Graphics &, const auto &) { return test_renderer; };
    }
    if (options.checks || options.panel || options.catalogue || options.folder || options.measure || options.compare || options.spots || options.gradients || options.browse || options.next || options.large || options.side_by_side || options.slider ||
        options.gallery || options.touch || options.touch_tour || options.report || options.updates || options.backup || options.chip || options.scroll || options.screenshots || options.manual_pictures || options.page_pictures || options.screen_colours)
        return finished(runScript(std::move(options), std::move(create_renderer), test_renderer.get()));
    return finished(runDesktop(std::move(options.start), std::move(create_renderer)));
}
