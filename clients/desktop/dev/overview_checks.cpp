#include "dev/script.h"

#include <algorithm>
#include <cmath>
#include <format>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
/// The late pictures of a moving view are larger than the area of the photo.
void checkMargin(Application & application, Script & script, Report & report)
{
    application.drawToImage(model::Size{1600, 900});
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const model::Point middle = script.middleOf(script.find("#photo"));
    const auto isClean = [&] {
        const model::Image window = application.graphics().screen().readImage();
        const Rml::Vector2f corner = script.find("#photo")->GetAbsoluteOffset(Rml::BoxArea::Content).Round();
        const Rml::Vector2f outer = script.find(".canvas")->GetAbsoluteOffset(Rml::BoxArea::Border).Round();
        const auto pixel = [&](float x, float y) { return window.pixels.begin() + (ptrdiff_t(y) * window.size.width + ptrdiff_t(x)) * 4; };
        const auto isBackground = [&](float x, float y) { return std::equal(pixel(x, y), pixel(x, y) + 4, pixel(outer.x + 2.0f, outer.y + 2.0f)); };
        return isBackground(corner.x - 1.0f, middle.y) && isBackground(middle.x, corner.y - 1.0f);
    };
    int frames = 0, clean = 0;
    for (const float direction : {1.0f, -1.0f})
        for (int i = 0; i < 40; ++i)
        {
            if (i % 4 == 0)
                script.wheel(direction, middle);
            script.runFor(1);
            ++frames;
            clean += isClean();
        }
    script.settle();
    report.check("the margin around the photo stays empty while zooming", clean == frames, std::format("{} of {}", clean, frames));
    application.drawToImage(std::nullopt);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
}
}

void checkCounts(Application & application, Script & script, Report & report)
{
    const auto shares = [&] {
        return script.find(".clipping .shadows")->GetInnerRML() + script.find(".clipping .highlights")->GetInnerRML();
    };
    const model::Rect all;
    application.editor().resetAll();
    application.editor().set(model::ParamId::exposure, 1.0f);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const std::string fitted = shares();
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    report.check("zooming keeps the numbers of the whole photo", application.view().region() != all && shares() == fitted, fitted);
    application.editor().set(model::ParamId::exposure, 2.0f);
    script.settle();
    const std::string edited = shares();
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    report.check("an edit changes them while zoomed in, and zooming out does not", edited != fitted && shares() == edited, edited);
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    script.click(script.middleOf(script.find("histogram .area")));
    script.settle();
    const std::string part = shares();
    script.click(script.middleOf(script.find("histogram .area")));
    script.settle();
    report.check("the switch in the histogram counts the visible part", part != edited && shares() == edited, part);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    application.editor().resetAll();
    script.settle();
}

void checkMap(Application & application, Script & script, Report & report)
{
    const View & view = application.view();
    const auto isShown = [&] { return script.find("#map")->IsVisible(true); };
    const auto at = [&](float x, float y) {
        const Rml::Vector2f corner = script.find("#map")->GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rml::Vector2f size = script.find("#map")->GetBox().GetSize();
        return model::Point{corner.x + size.x * x, corner.y + size.y * y};
    };
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const bool was_hidden = !isShown();
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    report.check("the map is there only while the photo is zoomed in", was_hidden && isShown());
    script.press(at(0.75f, 0.75f));
    script.settle();
    const model::Rect pressed = view.region();
    script.move(at(0.0f, 0.0f), true);
    script.runFor(50);
    script.release(at(0.0f, 0.0f));
    script.settle();
    report.check("a press and a drag in it move the view", std::abs(pressed.x + pressed.width * 0.5f - 0.75f) < 0.02f &&
        view.region().x == 0.0f && view.region().y == 0.0f, std::format("{:.3f}", pressed.x + pressed.width * 0.5f));
    script.key(SDLK_C);
    script.settle();
    const bool in_crop = isShown();
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool after_crop = isShown();
    script.key(SDLK_M);
    script.settle();
    const bool turned_off = !isShown();
    script.click(script.middleOf(script.find(".zoombar .map")));
    script.settle();
    report.check("the crop tool and M hide it", !in_crop && after_crop && turned_off && isShown());
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const auto onPhoto = [&](float x, float y) {
        Rml::Element * photo = script.find("#photo");
        const Rml::Vector2f corner = photo->GetAbsoluteOffset(Rml::BoxArea::Content), size = photo->GetBox().GetSize();
        return model::Point{corner.x + size.x * x, corner.y + size.y * y};
    };
    script.key(SDLK_Q);
    script.settle();
    script.startDrag(onPhoto(0.4f, 0.4f), onPhoto(0.5f, 0.5f), SDL_KMOD_LSHIFT);
    script.release(onPhoto(0.5f, 0.5f));
    script.settle();
    const model::Point centre = view.centre();
    const bool is_untouched = application.editor().document()->state()->spots.empty();
    script.key(SDLK_Q);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const model::Point wanted = *view.photoPoint({float(view.canvas().width) * 0.45f, float(view.canvas().height) * 0.45f});
    report.check("Shift and a drag zoom to the frame, also with the tool for spots", is_untouched && std::abs(centre.x - wanted.x) < 0.01f &&
        std::abs(centre.y - wanted.y) < 0.01f, std::format("{:.3f} {:.3f}", centre.x, centre.y));
    checkMargin(application, script, report);
}
}
