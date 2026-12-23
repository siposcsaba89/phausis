#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL_main.h>
#include <rawio/photo_files.h>
#include <render/gpu_renderer.h>
#include "app/resources.h"
#include "app/start.h"
#include "dev/preview_renderer.h"
#include "dev/script.h"
#include "dev/shared_preview_pictures.h"
#include "system/system.h"

namespace
{
using namespace desktop;

struct DevOptions
{
    StartOptions start;
    bool fake_renderer = false;
    bool shared = false;
    int delay = 0;
    bool measure = false;
    std::optional<std::filesystem::path> checks;
    std::optional<std::filesystem::path> screenshots;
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
        else if (argument == "--shared")
            options.shared = true;
        else if (argument == "--measure")
            options.measure = true;
        else if (next && argument == "--delay")
            options.delay = std::atoi(arguments[++i]);
        else if (next && argument == "--check")
            options.checks = fromUtf8(arguments[++i]);
        else if (next && argument == "--screenshots")
            options.screenshots = fromUtf8(arguments[++i]);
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

int runScript(DevOptions options, Parts parts, dev::PreviewRenderer * test_renderer)
{
    const SdlSession sdl;
    options.start.only_input_from = dev::Script::DEVICE;
    options.start.focus = false;
    options.start.hidden = options.screenshots.has_value();
    auto created = Application::create(options.start, std::move(parts));
    if (!created)
    {
        std::fprintf(stderr, "%s\n", created.error().message.c_str());
        return 1;
    }
    Application & application = **created;
    dev::Script script(application);
    script.settle();
    int result = options.checks ? dev::runChecks(application, script, *test_renderer, *options.checks) :
        options.measure ? dev::runMeasurements(application, script, *test_renderer) :
        dev::runScreenshots(application, script, *options.screenshots);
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
    system::useParentConsole();
    DevOptions options = readOptions(count, arguments);
    if (!options.fake_renderer)
    {
        if (options.shared || options.checks || options.measure)
        {
            std::fprintf(stderr, "--shared, --check and --measure need --fake-renderer.\n");
            return 2;
        }
        Parts parts{.renderer = std::make_shared<render::GpuRenderer>(std::make_shared<rawio::PhotoFiles>())};
        return options.screenshots ? runScript(std::move(options), std::move(parts), nullptr) :
                                     runDesktop(std::move(options.start), std::move(parts));
    }
    options.start.badge = "TEST RENDERER";
    auto renderer = std::make_shared<dev::PreviewRenderer>(std::make_shared<rawio::PhotoFiles>(),
        std::chrono::milliseconds(options.delay));
    Parts parts{.renderer = renderer};
    if (options.shared)
        parts.pictures = [renderer](gpu::Graphics & graphics, std::function<void()> on_ready)
            -> std::unique_ptr<PictureSource> {
            if (!graphics.sharedPictures())
            {
                std::fprintf(stderr, "This computer cannot share images. The pictures come through memory.\n");
                return std::make_unique<RendererPictures>(renderer, std::move(on_ready));
            }
            return std::make_unique<dev::SharedPreviewPictures>(graphics, renderer, std::move(on_ready));
        };
    if (options.checks || options.measure || options.screenshots)
        return runScript(std::move(options), std::move(parts), renderer.get());
    return runDesktop(std::move(options.start), std::move(parts));
}
