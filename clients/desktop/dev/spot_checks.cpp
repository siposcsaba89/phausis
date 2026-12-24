#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <vector>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
double now()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// Of the image, 0 to 1.
model::Point onImage(Application & application, Script & script, float x, float y)
{
    const Rml::Vector2f start = script.find("#spots")->GetAbsoluteOffset(Rml::BoxArea::Content);
    const PixelRect image = application.view().place({});
    return {start.x + image.x + x * image.width, start.y + image.y + y * image.height};
}

model::Point onWindow(Script & script, model::Point on_canvas)
{
    const Rml::Vector2f start = script.find("#spots")->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {start.x + on_canvas.x, start.y + on_canvas.y};
}

void drag(Script & script, model::Point from, float right, float down)
{
    script.press(from);
    script.move({from.x + right * 0.5f, from.y + down * 0.5f}, true);
    script.runFor(30);
    script.move({from.x + right, from.y + down}, true);
    script.runFor(30);
    script.release({from.x + right, from.y + down});
    script.settle();
}
}

void checkSpots(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    const auto spots = [&] { return editor.shownState()->spots; };
    const auto history = [&] { return editor.document()->history().position(); };
    const auto count = [&](size_t wanted) {
        const bool reached = script.waitUntil([&] { return spots().size() == wanted; }, 3000.0);
        script.settle();
        return reached;
    };
    const auto pictureOf = [&](size_t index) { return application.spots().marks().at(index); };
    editor.resetAll();
    script.settle();
    const size_t before = history();

    script.key(SDLK_Q);
    script.settle();
    script.click(onImage(application, script, 0.4f, 0.15f));
    const bool added = count(1) && !spots()[0].own_source;
    script.click(onImage(application, script, 0.7f, 0.2f));
    report.check("Q and a click repair a place, each as one step", application.tool() == Tool::Spots && added && count(2) &&
        history() == before + 2 && application.spots().selected() == 1);

    const model::Spot second = spots()[1];
    drag(script, onWindow(script, pictureOf(1).centre), 60.0f, 20.0f);
    const model::Spot moved = spots()[1];
    drag(script, onWindow(script, *pictureOf(1).source), -40.0f, 50.0f);
    const model::Spot from_there = spots()[1];
    script.wheel(3, onWindow(script, pictureOf(1).centre));
    script.waitUntil([&] { return !editor.isChanging() && history() == before + 5; }, 3000.0);
    script.settle();
    report.check("dragging moves the spot or its source and the wheel changes the size, each as one step",
        moved.centre.x > second.centre.x && from_there.centre == moved.centre && from_there.source != moved.source && from_there.own_source &&
        spots()[1].radius > from_there.radius && history() == before + 5, std::format("{} steps", history() - before));

    script.press(onWindow(script, pictureOf(0).centre));
    script.move(onImage(application, script, 0.5f, 0.5f), true);
    script.runFor(30);
    script.key(SDLK_ESCAPE);
    script.release(onImage(application, script, 0.5f, 0.5f));
    script.settle();
    const bool stays = application.tool() == Tool::Spots && history() == before + 5;
    script.key(SDLK_DELETE);
    report.check("Escape cancels a drag, Delete removes the spot and not the photo", stays && count(1) && editor.document() &&
        history() == before + 6 && !application.dialogs().isOpen());
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    const bool back = count(2);
    script.key(SDLK_H);
    script.settle();
    const bool hidden = application.spots().marks().empty();
    script.key(SDLK_H);
    script.settle();
    report.check("Ctrl+Z brings it back, and H hides the circles", back && hidden && application.spots().marks().size() == 2);

    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.waitUntil([&] { return application.comparison().isShown(); });
    script.settle();
    const bool compares = application.comparison().isOn() && application.tool() == Tool::None && script.find("#compare-line")->IsVisible(true);
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("before and after can be compared when there are only spots", compares && spots().size() == 2);
    editor.resetAll();
    script.settle();
}

void showSpots(Application & application, Script & script, const std::function<void(const std::string &)> & save)
{
    script.key(SDLK_Q);
    script.settle();
    for (const model::Point place : {model::Point{0.2f, 0.12f}, model::Point{0.62f, 0.2f}, model::Point{0.47f, 0.45f}})
    {
        const size_t old = application.editor().shownState()->spots.size();
        script.click(onImage(application, script, place.x, place.y));
        script.waitUntil([&] { return application.editor().shownState()->spots.size() > old; });
        script.settle();
    }
    save("spots");
    script.move(onImage(application, script, 0.47f, 0.45f));
    script.runFor(800);
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    script.runFor(500);
    save("spots_full");
    script.key(SDLK_Q);
    for (int i = 0; i < 3; ++i)
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
}

int measureSpots(Application & application, Script & script)
{
    Editor & editor = application.editor();
    const auto finishFrame = [&] { application.graphics().screen().waitForFrame(); };
    application.drawToImage(model::Size{1600, 900});
    for (const bool recovers : {false, true})
    {
        editor.resetAll();
        if (recovers)
        {
            editor.set(model::ParamId::highlights, -50.0f);
            editor.set(model::ParamId::shadows, 40.0f);
        }
        script.settle();
        script.key(SDLK_Q);
        script.settle();
        std::printf("%s, 1600 x 900\n", recovers ? "With highlights and shadows" : "Without highlights and shadows");
        for (const size_t wanted : {size_t(1), size_t(50)})
        {
            if (wanted > 1)
            {
                model::Spots many;
                for (size_t i = 0; i + 1 < wanted; ++i)
                {
                    const model::Point centre{0.06f + 0.09f * float(i % 10), 0.08f + 0.2f * float(i / 10)};
                    many.push_back({centre, 0.006f, {centre.x + 0.03f, centre.y + 0.02f}, true});
                }
                const double start = now();
                editor.set(model::ParamId::spots, many);
                script.settle();
                finishFrame();
                std::printf("  %zu spots at once: %.0f ms\n", many.size(), now() - start);
            }
            std::vector<double> times;
            for (int i = 0; i < 5; ++i)
            {
                const uint64_t picture = application.shownPicture();
                const double start = now();
                script.click(onImage(application, script, 0.5f, 0.17f));
                script.waitUntil([&] { return application.shownPicture() > picture; });
                finishFrame();
                times.push_back(now() - start);
                script.settle();
                script.runFor(600);
                if (i < 4)
                    script.key(SDLK_Z, SDL_KMOD_LCTRL);
                script.settle();
            }
            std::ranges::sort(times);
            std::printf("  click until the repaired picture, spot %zu: median %.1f ms, longest %.1f ms\n", wanted, times[2], times.back());

            const model::Point start_point = onWindow(script, application.spots().marks().at(wanted - 1).centre);
            script.press(start_point);
            script.move({start_point.x + 8.0f, start_point.y}, true);
            script.settle();
            times.clear();
            for (int i = 1; i <= 100; ++i)
            {
                const uint64_t picture = application.shownPicture();
                const double start = now();
                script.move({start_point.x + 8.0f + 3.0f * float(i % 50), start_point.y + float(i % 20)}, true);
                script.waitUntil([&] { return application.shownPicture() > picture; }, 1000.0);
                finishFrame();
                times.push_back(now() - start);
            }
            script.release(start_point);
            script.settle();
            std::ranges::sort(times);
            std::printf("  dragging among %zu, until the finished frame: median %.1f ms, 95 %% %.1f ms, longest %.1f ms\n", wanted,
                times[50], times[95], times.back());
        }
        script.key(SDLK_Q);
    }
    editor.resetAll();
    script.settle();
    return 0;
}
}
