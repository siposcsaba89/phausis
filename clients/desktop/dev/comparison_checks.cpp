#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

bool isVisible(Script & script, const char * selector)
{
    Rml::Element * element = script.find(selector);
    return element && element->IsVisible(true);
}

float middleX(Script & script, const char * selector)
{
    return script.middleOf(script.find(selector)).x;
}

struct Region
{
    int left = 0;
    int right = 0; /// columns of the window, without this one
};

/// The rows between the names of the sides and the handle.
std::vector<std::byte> pixelsOf(Application & application, Script & script, Region region)
{
    const model::Image window = application.graphics().screen().readImage();
    const Rml::Vector2f corner = script.find("#photo")->GetAbsoluteOffset(Rml::BoxArea::Content);
    const PixelRect photo = visiblePart(application.view().place({}), application.view().canvas());
    const int top = int(corner.y + photo.y + photo.height * 0.2f), bottom = int(corner.y + photo.y + photo.height * 0.4f);
    std::vector<std::byte> pixels;
    for (int y = top; y < bottom; ++y)
    {
        const auto row = window.pixels.begin() + y * ptrdiff_t(window.size.width) * 4;
        pixels.insert(pixels.end(), row + region.left * 4, row + region.right * 4);
    }
    return pixels;
}

/// Without the zoom buttons below and without what lies around the line.
struct Sides
{
    Region left;
    Region right;
};

Sides sidesOf(Application & application, Script & script)
{
    constexpr int STROKE = 3;
    const int corner = int(script.find("#photo")->GetAbsoluteOffset(Rml::BoxArea::Content).x);
    const CompareLine & line = application.comparison().line();
    const int column = corner + int(line.position());
    return {{corner + int(line.room().x), column - STROKE},
            {column + STROKE, corner + int(line.room().x + line.room().width)}};
}

void dragLine(Application & application, Script & script, float to)
{
    const model::Point handle = script.middleOf(script.find("#compare-line .handle"));
    script.press(handle);
    script.move({to, handle.y}, true);
    script.waitUntil([&] { return application.comparison().line().isDragging(); }, 500.0);
    script.release({to, handle.y});
    script.settle();
}
}

void checkComparison(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    const auto history = [&] { return editor.document()->history().position(); };
    const auto isOn = [&] { return application.comparison().isOn(); };
    const auto isShown = [&] { return isVisible(script, "#compare-line") && application.comparison().isShown(); };
    application.drawToImage(model::Size{1600, 900});
    editor.resetAll();
    script.settle();
    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.settle();
    report.check("without edits there are no two sides", !isOn() && script.find(".zoombar .split")->IsClassSet("off"));

    editor.set(model::ParamId::exposure, 1.0f);
    editor.set(model::ParamId::noise_reduction, std::string("off"));
    editor.set(model::ParamId::crop, color::Crop{0.1f, 0.2f, 0.7f, 0.6f});
    editor.set(model::ParamId::angle, 3.0f);
    script.settle();
    const size_t step = history();

    bool same_place = true, both_right = true;
    for (const bool full : {false, true})
    {
        script.key(full ? SDLK_1 : SDLK_0, SDL_KMOD_LCTRL);
        script.settle();
        script.key(SDLK_Y, SDL_KMOD_LSHIFT);
        script.settle();
        script.runFor(300);
        same_place &= isShown() && std::abs(middleX(script, "#compare-line") - middleX(script, "#photo")) <= 1.0f;
        dragLine(application, script, middleX(script, "#photo") + 87.0f);
        const Sides sides = sidesOf(application, script);
        const auto left = pixelsOf(application, script, sides.left), right = pixelsOf(application, script, sides.right);
        script.key(SDLK_ESCAPE);
        script.settle();
        both_right &= !isShown() && pixelsOf(application, script, sides.right) == right &&
            pixelsOf(application, script, sides.left) != left;
        script.key(SDLK_Y);
        script.settle();
        both_right &= pixelsOf(application, script, sides.left) == left;
        script.key(SDLK_Y);
        script.settle();
    }
    report.check("Shift+Y shows a line in the middle", same_place);
    report.check("each side has the same pixels as the whole picture, fitted and at 100 %", both_right);

    script.click(script.middleOf(script.find(".zoombar .split")));
    script.settle();
    script.runFor(300);
    const uint64_t shown = application.shownPicture(), asked = application.requestedPicture();
    const model::Rect region = application.view().region();
    const model::Point handle = script.middleOf(script.find("#compare-line .handle"));
    script.press(handle);
    int followed = 0;
    for (int i = 1; i <= 10; ++i)
    {
        const int frames = application.framesDrawn();
        script.move({handle.x + 20.0f * float(i), handle.y}, true);
        script.runFor(30);
        followed += application.framesDrawn() == frames + 1 && middleX(script, "#compare-line") == handle.x + 20.0f * float(i);
    }
    report.check("the line follows the pointer with one frame each and no new picture", followed == 10 && isShown() &&
        application.shownPicture() == shown && application.requestedPicture() == asked && application.view().region() == region,
        std::format("{} of 10", followed));
    script.move({5000.0f, handle.y}, true);
    script.runFor(30);
    const CompareLine & line = application.comparison().line();
    const bool stops_right = line.position() < line.room().x + line.room().width && !isVisible(script, "#side-after") &&
        isVisible(script, "#side-before");
    script.move({-5000.0f, handle.y}, true);
    script.runFor(30);
    report.check("it stays on the photo, and a side without room has no name", stops_right && line.position() > line.room().x &&
        isVisible(script, "#side-after") && !isVisible(script, "#side-before"));
    script.release(handle);
    script.settle();
    const int rest = application.framesDrawn();
    script.runFor(1000);
    report.check("two sides at rest draw nothing", application.framesDrawn() == rest);

    const model::Point beside{handle.x + 150.0f, handle.y + 90.0f};
    bool together = true;
    const auto together_until = [&](auto && reached) {
        const double end = now() + 5000.0;
        do
        {
            application.step(std::chrono::duration<double, std::milli>(5.0));
            together &= application.comparison().showsOnePart();
        }
        while (!reached() && now() < end);
        return reached();
    };
    script.press(beside);
    int pictures = 0;
    for (int i = 1; i <= 40; ++i)
    {
        const uint64_t before = application.shownPicture();
        script.move({beside.x - 6.0f * float(i), beside.y - 3.0f * float(i)}, true);
        together_until([&, until = now() + 16.0] { return now() >= until; });
        pictures += application.shownPicture() != before;
    }
    script.release({beside.x - 240.0f, beside.y - 120.0f});
    together_until([&] { return application.isSettled(); });
    report.check("the photo can be moved, new pictures appear meanwhile and always for both sides", together && pictures > 3 && isShown() &&
        application.view().region().x > region.x, std::format("{} pictures", pictures));
    script.wheel(-2, beside);
    script.key(SDLK_R);
    const bool turned = together_until([&] { return application.isSettled(); });
    report.check("zooming and turning keep both sides", together && turned && isShown() && isOn());
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("comparing is no edit", history() == step);

    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const uint64_t before_side = application.comparison().shownBefore();
    script.control("exposure")->ScrollIntoView();
    script.settle();
    script.press(script.onThumb("exposure"));
    script.move(script.onRail("exposure", 0.7f), true);
    script.runFor(200);
    script.release(script.onRail("exposure", 0.7f));
    script.settle();
    report.check("an edit renders only its side", isShown() && history() == step + 1 &&
        application.shownPicture() == application.requestedPicture() && application.comparison().shownBefore() == before_side);

    const auto endsWith = [&](SDL_Keycode key) {
        if (!isOn())
            script.key(SDLK_Y, SDL_KMOD_LSHIFT);
        script.settle();
        const bool was_shown = isShown();
        script.key(key);
        script.settle();
        return was_shown && !isOn() && !isVisible(script, "#compare-line") && !isVisible(script, "#side-after");
    };
    const bool by_escape = endsWith(SDLK_ESCAPE);
    const bool by_y = endsWith(SDLK_Y) && isVisible(script, ".badge.before");
    script.key(SDLK_Y);
    script.settle();
    const bool by_crop = endsWith(SDLK_C) && application.tool() == Tool::Crop;
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool by_picker = endsWith(SDLK_W) && application.tool() == Tool::Picker;
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool by_gallery = endsWith(SDLK_G) && application.isInGallery();
    script.key(SDLK_E);
    script.settle();
    report.check("Escape, Y, the crop tool, the picker and the gallery end it", by_escape && by_y && by_crop && by_picker && by_gallery,
        std::format("{} {} {} {} {}", by_escape, by_y, by_crop, by_picker, by_gallery));
    application.drawToImage(std::nullopt);
    editor.resetAll();
    script.settle();
}

void showComparison(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    Editor & editor = application.editor();
    editor.set(model::ParamId::noise_reduction, std::string("off"));
    editor.set(model::ParamId::angle, -4.0f);
    script.settle();
    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.settle();
    script.move(script.middleOf(script.find(".zoombar .split")));
    script.runFor(900);
    save("compare_fitted_" + name);
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    script.move(script.middleOf(script.find("#compare-line .handle")));
    script.runFor(300);
    save("compare_full_" + name);
    dragLine(application, script, middleX(script, "#photo") * 0.2f);
    save("compare_left_" + name);
    script.key(SDLK_ESCAPE);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    save("compare_after_" + name);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
}

int measureComparison(Application & application, Script & script)
{
    Editor & editor = application.editor();
    const auto print = [](const char * name, std::vector<double> times) {
        std::ranges::sort(times);
        std::printf("  %s: median %.1f ms, 95 %% %.1f ms, longest %.1f ms\n", name, times[times.size() / 2],
            times[times.size() * 95 / 100], times.back());
    };
    const auto finishFrame = [&] { application.graphics().screen().waitForFrame(); };
    application.drawToImage(model::Size{1600, 900});
    editor.resetAll();
    editor.set(model::ParamId::exposure, 0.5f);
    for (const bool other_detail : {false, true})
    {
        if (other_detail)
        {
            editor.set(model::ParamId::noise_reduction, std::string("off"));
            editor.set(model::ParamId::sharpening, 80.0f);
        }
        for (const SDL_Keycode key : {SDLK_0, SDLK_1}) // so nothing is ready from before
        {
            script.key(key, SDL_KMOD_LCTRL);
            script.settle();
        }
        std::printf("%s noise reduction, 1600 x 900, 100 %%\n", other_detail ? "Different" : "Equal");
        script.runFor(2000); // for a look at the graphics memory from outside
        double start = now();
        script.key(SDLK_Y, SDL_KMOD_LSHIFT);
        script.waitUntil([&] { return application.comparison().isShown(); });
        finishFrame();
        const double shown = now() - start;
        script.waitUntil([&] { return application.isSettled(); });
        std::printf("  start: both sides after %.0f ms, with all detail work after %.0f ms\n", shown, now() - start);

        std::vector<double> line, moved, finished;
        const model::Point handle = script.middleOf(script.find("#compare-line .handle"));
        script.press(handle);
        script.settle();
        for (int i = 1; i <= 100; ++i)
        {
            const int frames = application.framesDrawn();
            start = now();
            script.move({handle.x + 3.0f * float(i % 50), handle.y}, true);
            script.waitUntil([&] { return application.framesDrawn() > frames; });
            finishFrame();
            line.push_back(now() - start);
        }
        script.release(handle);
        script.settle();
        print("moving the line, until the finished frame", line);

        const model::Point beside{handle.x + 200.0f, handle.y + 100.0f};
        script.press(beside);
        for (int i = 1; i <= 100; ++i)
        {
            const uint64_t before = application.comparison().shownBefore();
            start = now();
            script.move({beside.x - 4.0f * float(i), beside.y}, true);
            script.waitUntil([&] { return application.comparison().shownBefore() > before; }, 1000.0);
            finishFrame();
            moved.push_back(now() - start);
        }
        script.release({beside.x - 400.0f, beside.y});
        script.settle();
        print("moving the photo, until both new sides", moved);
        for (int i = 0; i < 10; ++i)
        {
            const double zoom = application.view().zoom();
            start = now();
            script.wheel(i % 2 == 0 ? 1.0f : -1.0f, beside);
            script.waitUntil([&] { return application.view().zoom() != zoom; });
            script.waitUntil([&] { return application.isSettled(); });
            finishFrame();
            finished.push_back(now() - start);
        }
        print("one step of the wheel, with its animation and all detail work", finished);
        std::vector<double> edited;
        for (int i = 0; i < 10; ++i)
        {
            const uint64_t before = application.shownPicture();
            start = now();
            editor.set(model::ParamId::exposure, 0.5f + 0.1f * float(i % 2 + 1));
            script.waitUntil([&] { return application.shownPicture() > before && application.shownPicture() == application.requestedPicture(); });
            finishFrame();
            edited.push_back(now() - start);
            script.settle();
        }
        print("an exposure edit, until the finished side", edited);
        script.runFor(2000);
        script.key(SDLK_ESCAPE);
        script.settle();
        script.runFor(1500);
    }
    return 0;
}
}
