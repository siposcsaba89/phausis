#include <cmath>
#include <format>
#include <app/dialogs.h>
#include <dev/report.h>
#include <dev/script.h>

namespace desktop::dev
{
namespace
{
constexpr SDL_FingerID FIRST = 1, SECOND = 2;

class Fingers
{
public:
    explicit Fingers(Script & script) : m_script(script) {}

    void down(SDL_FingerID finger, model::Point point) { send(SDL_EVENT_FINGER_DOWN, finger, point); }
    void up(SDL_FingerID finger, model::Point point) { send(SDL_EVENT_FINGER_UP, finger, point); }
    void move(SDL_FingerID finger, model::Point from, model::Point to)
    {
        for (int i = 1; i <= 10; ++i)
            send(SDL_EVENT_FINGER_MOTION, finger, {from.x + (to.x - from.x) * float(i) / 10.0f, from.y + (to.y - from.y) * float(i) / 10.0f});
    }
    void tap(model::Point point)
    {
        down(FIRST, point);
        up(FIRST, point);
        m_script.settle();
    }
    /// Moves two fingers apart and says how much the zoom has grown.
    double pinch(const std::function<const View &()> & view, model::Point middle)
    {
        const model::Point left{middle.x - 40.0f, middle.y}, right{middle.x + 40.0f, middle.y};
        const double before = view().zoom();
        down(FIRST, left);
        down(SECOND, right);
        move(FIRST, left, {left.x - 60.0f, left.y});
        move(SECOND, right, {right.x + 60.0f, right.y});
        const PixelRect place = view().place({});
        up(FIRST, {left.x - 60.0f, left.y});
        up(SECOND, {right.x + 60.0f, right.y});
        m_script.settle();
        return view().place({}) == place && !view().isMoving() ? view().zoom() / before : 0.0;
    }
    bool hold(model::Point point, Application & application)
    {
        down(FIRST, point);
        m_script.runFor(650);
        const bool is_open = application.dialogs().isMenu();
        up(FIRST, point);
        m_script.settle();
        return is_open && application.dialogs().isMenu();
    }
private:
    void send(SDL_EventType type, SDL_FingerID finger, model::Point point)
    {
        m_script.finger(type, finger, point);
        m_script.runFor(8);
    }

    Script & m_script;
};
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
    report.check("and on a photo of the gallery", fingers.hold(on_tile, application) && isInside());
    closeMenu();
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
