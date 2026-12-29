#include <cmath>
#include <format>
#include <app/dialogs.h>
#include <dev/fingers.h>
#include <dev/report.h>
#include <dev/script.h>

namespace desktop::dev
{
namespace
{
void checkGrabs(Application & application, Script & script, Report & report)
{
    Fingers fingers(script);
    Editor & editor = application.editor();
    const auto start = *editor.shownState();
    const auto grab = [&](model::Point point, model::Point way) {
        fingers.down(FIRST, point);
        script.runFor(application.shared().settings.now().slider_hold + 50.0);
        fingers.move(FIRST, point, {point.x + way.x, point.y + way.y});
    };
    const auto takeBack = [&](model::Point point, model::Point way, const std::string & what) {
        const auto before = *editor.shownState();
        grab(point, way);
        const bool has_moved = *editor.shownState() != before;
        fingers.down(SECOND, script.onCurve(0.1f, 0.9f));
        const bool is_back = *editor.shownState() == before && !editor.isChanging();
        fingers.up(FIRST, point);
        fingers.up(SECOND, script.onCurve(0.1f, 0.9f));
        script.runFor(600);
        report.check("a second finger takes back " + what, has_moved && is_back && *editor.shownState() == before);
        grab(point, way);
        const bool has_moved_again = *editor.shownState() != before;
        fingers.cancel(FIRST, point);
        script.runFor(600);
        report.check("and so does the system", has_moved_again && *editor.shownState() == before && !editor.isChanging());
    };

    script.find(".section[section=\"curve\"] .fold")->ScrollIntoView();
    script.settle();
    if (!script.find("#curve")->IsVisible(true))
        script.click(script.middleOf(script.find(".section[section=\"curve\"] .fold")));
    script.find("#curve")->ScrollIntoView();
    script.settle();
    const model::Point on_line = script.onCurve(0.5f, 0.5f);
    fingers.tap(on_line);
    script.runFor(600);
    grab(on_line, {0.0f, -1.0f});
    fingers.up(FIRST, {on_line.x, on_line.y - 1.0f});
    script.runFor(600);
    const CurvePoints points = application.curve().points();
    const float height = script.find("#curve")->GetClientHeight();
    const float moved = points.size() == 3 ? (points[1].y() - points[1].x()) * height : 0.0f;
    report.check("a point of the curve goes by one pixel", std::abs(moved - 1.0f) < 0.3f, std::format("{:.2f}", moved));
    takeBack(on_line, {0.0f, -30.0f}, "a point of the curve");
    editor.resetAll();
    script.settle();

    script.key(SDLK_Q);
    script.settle();
    const model::Point spot = script.middleOf(script.find("#photo"));
    fingers.tap(spot);
    script.rest();
    script.runFor(600);
    const auto with_spot = *editor.shownState();
    grab(spot, {2.0f, 0.0f});
    const bool has_moved = with_spot.spots.size() == 1 && editor.shownState()->spots != with_spot.spots;
    fingers.up(FIRST, {spot.x + 2.0f, spot.y});
    script.rest();
    report.check("a spot goes by two pixels", has_moved && editor.shownState()->spots.size() == 1 && !application.dialogs().isMenu());
    takeBack(spot, {40.0f, 0.0f}, "a spot");
    script.key(SDLK_Q);
    script.settle();
    editor.resetAll();
    script.settle();
    report.check("and nothing is left", *editor.shownState() == start);
}
}

int runTouchChecks(Application & application, Script & script)
{
    Report report;
    Fingers fingers(script);
    Editor & editor = application.editor();
    const auto grown = [](double factor) { return std::format("{:.2f}", factor); };
    const auto closeMenu = [&] {
        application.dialogs().closeMenu();
        script.settle();
    };
    const auto isInside = [&] {
        Rml::Element * menu = application.dialogs().document().GetElementById("menu");
        const Rml::Vector2f corner = menu->GetAbsoluteOffset(Rml::BoxArea::Border), size = menu->GetBox().GetSize(Rml::BoxArea::Border);
        const Rml::Vector2i window = application.ui().context().GetDimensions();
        return corner.x >= 0.0f && corner.y >= 0.0f && corner.x + size.x <= float(window.x) && corner.y + size.y <= float(window.y);
    };

    script.settle();
    if (!editor.document())
    {
        report.check("a photo is open", false);
        return report.finish();
    }
    const auto start = *editor.shownState();
    const model::Point photo = script.middleOf(script.find("#photo"));
    const double in_editor = fingers.pinch([&]() -> const View & { return application.view(); }, photo);
    report.check("two fingers zoom in the editor", in_editor > 1.5, grown(in_editor));

    script.scrollTo("exposure");
    script.settle();
    const model::Point thumb = script.onThumb("exposure"), aside = script.onRail("exposure", 0.9f);
    fingers.down(FIRST, thumb);
    fingers.move(FIRST, thumb, aside);
    const bool has_moved = *editor.shownState() != start;
    fingers.down(SECOND, photo);
    const bool is_back = *editor.shownState() == start;
    fingers.move(FIRST, aside, thumb);
    fingers.up(FIRST, thumb);
    fingers.up(SECOND, photo);
    script.rest();
    report.check("a second finger takes a moving slider back", has_moved && is_back && *editor.shownState() == start && !editor.isChanging());
    script.runFor(600); // two presses at one place are a double click, which resets the slider
    fingers.down(FIRST, thumb);
    fingers.move(FIRST, thumb, aside);
    fingers.up(FIRST, aside);
    script.settle();
    report.check("one finger alone moves it", *editor.shownState() != start);
    editor.resetAll();
    script.settle();

    checkGrabs(application, script, report);

    script.key(SDLK_C);
    script.settle();
    const auto cropped = *editor.shownState();
    const model::Point corner = script.onCrop(0.0f, 0.0f), inner = script.onCrop(0.3f, 0.3f);
    fingers.down(FIRST, corner);
    fingers.move(FIRST, corner, inner);
    const bool crop_moved = *editor.shownState() != cropped;
    fingers.down(SECOND, script.onCrop(0.9f, 0.9f));
    fingers.up(FIRST, inner);
    fingers.up(SECOND, script.onCrop(0.9f, 0.9f));
    script.settle();
    report.check("and a crop", crop_moved && *editor.shownState() == cropped);
    script.key(SDLK_ESCAPE);
    script.settle();

    report.check("a finger that rests opens the menu in the editor", fingers.hold(photo, application) && isInside());
    closeMenu();
    script.key(SDLK_G);
    script.settle();
    Rml::Element * tile = application.ui().gallery().elementOf(application.gallery().current());
    const model::Point on_tile = script.middleOf(tile);
    if (application.shared().is_for_touch())
    {
        fingers.hold(on_tile, application);
        report.check("on a photo of the gallery it chooses the photo", application.touchGallery().isChoosing() && application.gallery().selectedCount() == 1);
        script.key(SDLK_AC_BACK);
        script.settle();
        report.check("the back button ends choosing", !application.touchGallery().isChoosing());
    }
    else
    {
        report.check("and on a photo of the gallery", fingers.hold(on_tile, application) && isInside());
        closeMenu();
    }
    fingers.down(FIRST, on_tile);
    fingers.down(SECOND, {on_tile.x + 50.0f, on_tile.y});
    script.runFor(650);
    fingers.up(FIRST, on_tile);
    fingers.up(SECOND, {on_tile.x + 50.0f, on_tile.y});
    script.settle();
    report.check("two fingers do nothing there", !application.dialogs().isOpen() && !script.find("#large-photo")->IsVisible(true));

    script.key(SDLK_SPACE);
    script.settle();
    const model::Point large = script.middleOf(script.find("#large-photo"));
    const double in_large = fingers.pinch([&]() -> const View & { return application.large().view(); }, large);
    report.check("two fingers zoom in the large view", in_large > 1.5, grown(in_large));
    report.check("a finger that rests opens the menu there", fingers.hold(large, application) && isInside());
    closeMenu();
    script.key(SDLK_ESCAPE);
    script.settle();

    script.key(SDLK_A, SDL_KMOD_LCTRL);
    script.settle();
    script.key(SDLK_C);
    script.settle();
    const auto & beside = application.sideBySide();
    const double in_both = beside.isOpen() ? fingers.pinch([&]() -> const View & { return beside.view(); },
        script.middleOf(beside.elementOf(1))) : 0.0;
    report.check("two fingers zoom two photos", in_both > 1.5, grown(in_both));
    const View & first = beside.photos().views().view(0), & second = beside.photos().views().view(1);
    report.check("both of them", !first.isFit() && !second.isFit() && std::abs(first.centre().x - second.centre().x) < 0.02f);
    return report.finish();
}
}
