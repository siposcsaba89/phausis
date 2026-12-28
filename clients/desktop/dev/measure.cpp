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
std::vector<double> drag(Application & application, Script & script, const char * param, int steps = 200, double pause = 0.0)
{
    std::vector<double> times;
    script.scrollTo(param);
    script.press(script.onThumb(param));
    script.waitUntil([&] { return application.editor().isChanging(); });
    int frames = 0;
    for (int i = 0; i < steps; ++i)
    {
        const uint64_t asked = application.requestedPicture();
        const int drawn = application.framesDrawn();
        const model::Point point = script.onRail(param, 0.5f + 0.1f * float(i % 50 + 1) / 50.0f);
        const double start = now();
        script.move(point, true);
        script.waitUntil([&] { return application.requestedPicture() > asked &&
            application.shownPicture() == application.requestedPicture(); }, 1000.0);
        application.graphics().screen().waitForFrame();
        times.push_back(now() - start);
        if (pause > 0.0)
            script.runFor(pause);
        frames += application.framesDrawn() - drawn;
    }
    std::printf("%.2f frames for each step\n", double(frames) / steps);
    script.key(SDLK_ESCAPE);
    script.release(script.onThumb(param));
    script.settle();
    return times;
}

/// From a new sharpening until the picture with all detail work, and the exposure while that work runs.
void changeDetail(Application & application, Script & script)
{
    std::vector<double> finished, moved;
    script.scrollTo("sharpening");
    const auto isShown = [&] { return application.shownPicture() == application.requestedPicture(); };
    for (int i = 0; i < 10; ++i)
    {
        const uint64_t asked = application.requestedPicture();
        const double start = now();
        script.click(script.onRail("sharpening", 0.3f + 0.05f * float(i)));
        script.waitUntil([&] { return application.shownPicture() > asked && isShown(); });
        application.graphics().screen().waitForFrame();
        finished.push_back(now() - start);
    }
    print("Sharpening, from input to the finished picture", finished);
    for (int i = 0; i < 10; ++i)
    {
        script.scrollTo("sharpening");
        const uint64_t before = application.requestedPicture();
        script.click(script.onRail("sharpening", 0.3f + 0.05f * float(i)));
        script.waitUntil([&] { return application.requestedPicture() > before; }, 1000.0);
        script.scrollTo("exposure");
        script.press(script.onThumb("exposure"));
        for (int step = 0; step < 10; ++step)
        {
            const uint64_t asked = application.requestedPicture();
            const double start = now();
            script.move(script.onRail("exposure", 0.5f + 0.01f * float(step + 1)), true);
            script.waitUntil([&] { return application.shownPicture() > asked; }, 1000.0);
            application.graphics().screen().waitForFrame();
            moved.push_back(now() - start);
            script.runFor(50);
        }
        script.key(SDLK_ESCAPE);
        script.release(script.onThumb("exposure"));
        script.settle();
    }
    print("Exposure during the detail work", moved);
}

/// From the key to the first and to the finished picture of the next photo.
bool goThrough(Application & application, Script & script, SDL_Keycode key, int photos)
{
    std::vector<double> first, finished;
    for (int i = 0; i < photos; ++i)
    {
        script.runFor(1500);
        const uint64_t asked = application.requestedPicture();
        const double start = now();
        script.key(key);
        if (!script.waitUntil([&] { return application.shownPicture() > asked; }))
            break;
        first.push_back(now() - start);
        script.settle();
        finished.push_back(now() - start);
    }
    if (first.empty())
        return false;
    print("Next photo, from the key to the first picture", first);
    print("Next photo, from the key to the finished picture", finished);
    return true;
}
}

int runMeasurements(Application & application, Script & script)
{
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
    print("The same with a pause after each step", drag(application, script, "exposure", 40, 500.0));
    changeDetail(application, script);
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

int measureSlider(Application & application, Script & script)
{
    if (!script.settle())
        return 1;
    print("Exposure, from input to finished frame", drag(application, script, "exposure"));
    print("The same with a pause after each step", drag(application, script, "exposure", 40, 200.0));
    return 0;
}

int measureNextPhoto(Application & application, Script & script)
{
    constexpr int PHOTOS = 8, QUICK = 5;
    const auto position = [&] { return application.gallery().positionOf(application.gallery().current()); };
    const auto printMemory = [] { std::printf("Private memory %.0f MB\n", double(system::privateMemory()) / MEGABYTE); };
    if (!script.settle() || application.isInGallery())
        return 1;
    for (const SDL_Keycode key : {SDLK_RIGHT, SDLK_LEFT})
        if (!goThrough(application, script, key, PHOTOS))
            return 1;
    script.runFor(1500);
    printMemory();

    std::vector<double> times;
    for (const SDL_Keycode key : {SDLK_RIGHT, SDLK_LEFT, SDLK_RIGHT})
    {
        const int before = position();
        for (int i = 0; i < QUICK; ++i)
        {
            script.key(key);
            script.runFor(100);
        }
        const double start = now();
        script.settle();
        times.push_back(now() - start);
        std::printf("%d quick keys went %d photos\n", QUICK, std::abs(position() - before));
        script.runFor(1500);
    }
    print("After the quick keys, to the finished picture", times);
    printMemory();

    const int frames = application.framesDrawn();
    int steps = 0;
    std::printf("At rest\n");
    std::fflush(stdout);
    for (const double end = now() + 20'000.0; now() < end; ++steps)
        application.step(std::chrono::duration<double, std::milli>(end - now()));
    std::printf("20 s at rest: %d steps, %d frames\n", steps, application.framesDrawn() - frames);
    std::fflush(stdout);
    return 0;
}

int measureBrowsing(Application & application, Script & script)
{
    if (!script.settle())
        return 1;
    if (application.isInGallery())
    {
        script.runFor(1500);
        const double start = now();
        script.key(SDLK_RIGHT);
        script.key(SDLK_RETURN);
        script.waitUntil([&] { return application.firstPictureTime() > 0.0; });
        std::printf("First photo of this start, until its first picture %.1f ms\n", now() - start);
        return 0;
    }
    if (!goThrough(application, script, SDLK_RIGHT, 8))
        return 1;

    application.showGallery();
    script.settle();
    const int frames = application.framesDrawn();
    int steps = 0;
    std::printf("In the gallery\n");
    std::fflush(stdout);
    for (const double end = now() + 135'000.0; now() < end; ++steps)
        application.step(std::chrono::duration<double, std::milli>(end - now()));
    std::printf("135 s in the gallery: %d steps, %d frames\n", steps, application.framesDrawn() - frames);
    const double start = now();
    application.showEditor();
    script.waitUntil([&] { return !application.isInGallery() && application.isSettled(); });
    std::printf("Back to the finished picture %.1f ms\n", now() - start);
    return 0;
}
}
