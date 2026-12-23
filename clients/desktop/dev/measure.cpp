#include "dev/script.h"

#include <algorithm>
#include <cstdio>
#include "system/system.h"

namespace desktop::dev
{
namespace
{
constexpr double MEGABYTE = 1024.0 * 1024.0;

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

void print(const char * name, std::vector<double> times)
{
    std::ranges::sort(times);
    std::printf("%s: median %.1f ms, 95 %% %.1f ms, longest %.1f ms, %zu times\n", name, times[times.size() / 2],
        times[times.size() * 95 / 100], times.back(), times.size());
}

int printReasons(const DrawReasons & reasons, const std::vector<int> & before)
{
    int all = 0;
    for (int i = 0; i < int(DrawReason::Count); ++i)
        if (const int count = reasons.count(DrawReason(i)) - before[size_t(i)])
        {
            std::printf("  %s: %d\n", std::string(nameOf(DrawReason(i))).c_str(), count);
            all += count;
        }
    return all;
}

/// From the input event until the graphics chip has finished the frame with the picture.
std::vector<double> drag(Application & application, Script & script, const char * param)
{
    std::vector<double> times;
    script.press(script.onThumb(param));
    script.waitUntil([&] { return application.editor().isChanging(); });
    for (int i = 0; i < 200; ++i)
    {
        const uint64_t asked = application.requestedPicture();
        const model::Point point = script.onRail(param, 0.5f + 0.1f * float(i % 50 + 1) / 50.0f);
        const double start = now();
        script.move(point, true);
        script.waitUntil([&] { return application.requestedPicture() > asked &&
            application.shownPicture() == application.requestedPicture(); }, 1000.0);
        application.graphics().screen().waitForFrame();
        times.push_back(now() - start);
    }
    script.key(SDLK_ESCAPE);
    script.release(script.onThumb(param));
    script.settle();
    return times;
}
}

int runMeasurements(Application & application, Script & script, PreviewRenderer &)
{
    std::printf("The pictures come from the TEST renderer, not from a raw photo.\n");
    if (!script.settle())
        return 1;
    std::printf("%s, %s\n", application.graphics().device().info().name.c_str(),
        application.graphics().device().info().driver.c_str());
    std::printf("First frame %.0f ms, first picture %.0f ms after the start of the program\n",
        application.firstFrameTime(), application.firstPictureTime());
    const model::Size size = application.graphics().screen().size();
    std::printf("Window %d x %d, private memory %.0f MB\n", size.width, size.height,
        double(system::privateMemory()) / MEGABYTE);
    script.runFor(1500);

    std::vector<int> before;
    for (int i = 0; i < int(DrawReason::Count); ++i)
        before.push_back(application.reasons().count(DrawReason(i)));
    const int frames = application.framesDrawn();
    script.runFor(30000);
    std::printf("Idle for 30 s: %d frames\n", application.framesDrawn() - frames);
    printReasons(application.reasons(), before);

    print("Exposure, from input to finished frame, includes the wait for the compositor",
        drag(application, script, "exposure"));
    application.drawToImage(model::Size{1600, 900});
    script.settle();
    print("The same without the screen, 1600 x 900", drag(application, script, "exposure"));
    application.drawToImage(model::Size{3840, 2160}, 2.0f);
    script.settle();
    print("The same without the screen, 3840 x 2160", drag(application, script, "exposure"));
    application.drawToImage(std::nullopt);
    script.settle();
    std::printf("Private memory at the end %.0f MB\n", double(system::privateMemory()) / MEGABYTE);
    return 0;
}
}
