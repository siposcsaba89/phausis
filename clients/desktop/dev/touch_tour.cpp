#include <algorithm>
#include <cmath>
#include <format>
#include <dev/fingers.h>
#include <dev/report.h>

namespace desktop::dev
{
namespace
{
class Tour
{
public:
    Tour(Application & application, Script & script, Report & report, std::filesystem::path folder, std::string direction, float dp) :
        m_application(application), m_script(script), m_fingers(script), m_report(report), m_folder(std::move(folder)),
        m_direction(std::move(direction)), m_dp(dp)
    {
    }

    void run()
    {
        save("1_photo");
        const model::EditState start = state();
        m_report.check(m_direction + ", no tools at first", !isOpen());
        useSliders(start);
        for (const char * name : {"white_balance", "colour", "detail", "lens"})
        {
            openGroup(name);
            save(std::string("2_") + name);
        }
        useCurve(start);
        useCrop(start);
        useWhiteBalance(start);
        compare();
        useSpots(start);
        tap(".bar .marks");
        save("8_marks");
        openGroup("light");
        tap("#histogram");
        save("10_tones");
        tap("#topbar .key icon[name=\"more\"]");
        save("9_more");
        m_script.key(SDLK_ESCAPE);
        m_script.settle();
        tap(".panel-head .below, .panel-head .beside");
        tap("#topbar .key icon[name=\"back\"]");
        m_report.check(m_direction + ", back to the gallery", m_application.isInGallery());
        save("11_gallery");
        useFolders();
        tap("#settings-button");
        save("12_settings");
        m_script.key(SDLK_ESCAPE);
        m_script.key(SDLK_SPACE);
        save("13_large");
        m_script.key(SDLK_ESCAPE);
        m_script.settle();
    }

    void scrollCurve()
    {
        const model::EditState start = state();
        openGroup("curve");
        m_script.settle();
        const model::Point empty = m_script.onCurve(0.25f, 0.8f);
        drag(empty, {empty.x, empty.y - 60.0f * m_dp}, {});
        m_report.check(m_direction + ", beside its line the curve scrolls", state() == start && m_script.find(".settings")->GetScrollTop() > 0.0f);
    }
private:
    model::EditState state() const { return *m_application.editor().shownState(); }
    bool isOpen() { return m_script.find("#editor.open"); }

    void save(const std::string & name)
    {
        m_script.settle();
        m_script.runFor(250);
        m_script.settle();
        m_script.savePicture(m_folder / (name + "_" + m_direction + ".jpg"));
    }

    Rml::Element * visible(const std::string & selector)
    {
        Rml::ElementList found;
        m_application.ui().document().QuerySelectorAll(found, selector);
        for (Rml::Element * element : found)
            if (element->IsVisible(true))
                return element;
        m_report.check(m_direction + ", there is " + selector, false);
        return nullptr;
    }

    void tap(const std::string & selector)
    {
        if (Rml::Element * element = visible(selector))
            tap(m_script.middleOf(element));
    }

    void tap(model::Point point)
    {
        if (point == m_tapped)
            m_script.runFor(550); // not a double tap
        m_tapped = point;
        m_fingers.tap(point);
        m_script.settle();
    }

    void openGroup(const std::string & id)
    {
        if (!m_script.find(".names button.on icon[name=\"" + id + "\"]"))
            tap(".names icon[name=\"" + id + "\"]");
    }

    void drag(model::Point from, model::Point to, const std::string & picture)
    {
        m_fingers.down(FIRST, from);
        m_fingers.move(FIRST, from, to);
        if (!picture.empty())
            save(picture);
        m_fingers.up(FIRST, to);
        m_script.settle();
    }

    void useSliders(const model::EditState & start)
    {
        openGroup("light");
        m_report.check(m_direction + ", a name opens its tools", isOpen());
        save("2_light");
        const model::Point thumb = m_script.onThumb("exposure"), low = m_script.onRail("exposure", 0.0f), high = m_script.onRail("exposure", 1.0f);
        const model::Point from{thumb.x - 40.0f * m_dp, thumb.y - 25.0f * m_dp}, to{from.x + (high.x - low.x) * 0.2f, from.y};
        drag(from, to, "3_slider");
        const float moved = (m_script.onThumb("exposure").x - thumb.x) / (high.x - low.x);
        m_report.check(m_direction + ", the knob goes as far as the finger", std::abs(moved - 0.2f) < 0.01f, std::format("{:.3f}", moved));
        m_report.check(m_direction + ", a dot shows the change", visible(".names button.on .dot"));
        tap(".bar icon[name=\"undo\"]");
        m_report.check(m_direction + ", undo", state() == start);

        drag(thumb, {thumb.x + 3.0f * m_dp, thumb.y + 60.0f * m_dp}, {});
        m_report.check(m_direction + ", up and down changes nothing", state() == start);
        tap(".control[param=\"exposure\"] button.value");
        tap(".fine button:last-child");
        save("3_small_steps");
        m_report.check(m_direction + ", a small step", state() != start);
        tap("#help .two button");
        m_report.check(m_direction + ", back to the standard value", state() == start);
        tap(m_script.middleOf(m_script.find("#photo")));
        m_report.check(m_direction + ", a tap beside it closes the small steps", !m_script.find("#help")->IsVisible());

        drag(from, to, {});
        const model::Point place = m_script.onRail("exposure", 0.5f);
        m_fingers.tap(place);
        m_fingers.tap(place);
        m_script.rest();
        m_report.check(m_direction + ", a double tap resets", state() == start);
        tap(".panel-head .below, .panel-head .beside");
        m_report.check(m_direction + ", the tools close", !isOpen());
    }

    void useCurve(const model::EditState & start)
    {
        openGroup("curve");
        const auto count = [&] { return m_application.curve().points().size(); };
        const auto dots = [&] {
            Rml::ElementList found;
            m_script.find("#curve")->QuerySelectorAll(found, ".point");
            return found.size();
        };
        const model::Point empty = m_script.onCurve(0.25f, 0.8f), on_line = m_script.onCurve(0.5f, 0.5f);
        const model::Point near_line{on_line.x + 14.0f * m_dp, on_line.y + 14.0f * m_dp};
        m_fingers.down(FIRST, empty);
        m_script.runFor(700);
        m_fingers.up(FIRST, {empty.x + 8.0f * m_dp, empty.y});
        m_script.settle();
        m_report.check(m_direction + ", a slow tap adds a point to the curve", count() == 3 && dots() == 3);
        tap(".bar icon[name=\"undo\"]");
        m_script.runFor(550);
        for (const size_t points : {3, 2})
        {
            m_fingers.tap(empty);
            m_fingers.tap(empty);
            m_script.rest();
            m_report.check(m_direction + (points == 3 ? ", a double tap on an empty place adds one" : ", and on a point removes it"), count() == points);
            m_script.runFor(550);
        }

        drag(near_line, {near_line.x, near_line.y - 40.0f * m_dp}, {});
        const auto points = m_application.curve().points();
        const float moved = points.size() == 3 ? (points[1].y() - points[1].x()) * m_script.find("#curve")->GetClientHeight() / m_dp : 0.0f;
        m_report.check(m_direction + ", a finger near the line adds a point and moves it", std::abs(moved - 40.0f) < 1.5f, std::format("{:.1f} dp", moved));
        save("4_curve");
        tap(".bar icon[name=\"undo\"]");
        m_report.check(m_direction + ", which is one change", state() == start);

        m_fingers.down(FIRST, near_line);
        m_fingers.move(FIRST, near_line, {near_line.x, near_line.y - 40.0f * m_dp});
        const bool has_changed = state() != start;
        m_fingers.down(SECOND, empty);
        m_fingers.up(FIRST, near_line);
        m_fingers.up(SECOND, empty);
        m_script.settle();
        m_report.check(m_direction + ", a second finger takes the point back", has_changed && state() == start);

        m_fingers.tap(m_script.onCurve(0.6f, 0.6f));
        m_script.rest();
        const model::Point point = m_script.onCurve(0.6f, 0.6f);
        const model::Point beside{point.x + 25.0f * m_dp, point.y + 15.0f * m_dp};
        drag(beside, {beside.x, beside.y - 30.0f * m_dp}, {});
        m_report.check(m_direction + ", a point of the curve moves", count() == 3 && state() != start);
        tap(".curve-group .two button");
        m_report.check(m_direction + ", the point goes away", state() == start);
    }

    void useFolders()
    {
        if (!m_application.explorer().settings().folders_shown)
            tap("#topbar .folders-button");
        const auto rows = [&] {
            Rml::ElementList all, seen;
            m_script.find("#tree")->QuerySelectorAll(all, ".folder");
            for (Rml::Element * row : all)
                if (row->IsVisible(true) && !row->IsClassSet("title"))
                    seen.push_back(row);
            std::ranges::sort(seen, {}, &Rml::Element::GetAbsoluteTop);
            return seen;
        };
        const float width = m_script.find("#tree .rows")->GetClientWidth();
        bool is_readable = width > 0.0f;
        for (const auto & [place, part] : {std::pair(3, ".label"), {6, ".label"}, {2, ".arrow"}, {4, ".label"}, {1, ".label"}})
        {
            const Rml::ElementList before = rows();
            if (before.empty())
                break;
            tap(m_script.middleOf(before[std::min(before.size() - 1, size_t(place))]->QuerySelector(part)));
            m_script.runFor(200);
            const Rml::ElementList after = rows();
            is_readable &= !after.empty() && m_script.find("#tree .rows")->GetClientWidth() == width &&
                std::ranges::all_of(after, [&](Rml::Element * row) { return row->QuerySelector(".label")->GetClientWidth() > 20.0f * m_dp; });
        }
        save("20_folders");
        m_report.check(m_direction + ", the names of the folders stay after taps", is_readable);
    }

    void useCrop(const model::EditState & start)
    {
        tap(".names icon[name=\"crop\"]");
        const model::Point corner = m_script.onCrop(0.0f, 0.0f);
        const model::Point inside{corner.x + 20.0f * m_dp, corner.y + 20.0f * m_dp};
        drag(inside, {inside.x + 90.0f * m_dp, inside.y + 60.0f * m_dp}, {});
        drag(m_script.onThumb("angle"), m_script.onRail("angle", 0.55f), {});
        save("5_crop");
        m_report.check(m_direction + ", crop", state() != start);
        tap(".crop-panel .done");
        m_report.check(m_direction + ", the crop stays", state() != start && m_application.tool() == Tool::None);
        tap(".bar icon[name=\"undo\"]");
        m_report.check(m_direction + ", undo of the crop", state() == start);
    }

    void useWhiteBalance(const model::EditState & start)
    {
        openGroup("white_balance");
        tap(".panel icon[name=\"pipette\"]");
        save("6_picker");
        tap(m_script.middleOf(m_script.find("#photo")));
        m_report.check(m_direction + ", the white balance is picked", state() != start);
    }

    void compare()
    {
        tap(".bar icon[name=\"split\"]");
        save("7_before_after");
        tap(".bar icon[name=\"split\"]");
        tap(".bar icon[name=\"compare\"]");
        save("7_before");
        tap(".bar icon[name=\"compare\"]");
        tap(".panel-head icon[name=\"reset\"]");
    }

    void useSpots(const model::EditState & start)
    {
        tap(".names icon[name=\"spots\"]");
        const model::Point middle = m_script.middleOf(m_script.find("#photo"));
        tap(model::Point{middle.x - 60.0f * m_dp, middle.y});
        tap(".spot-group .two button:last-child");
        save("18_spots");
        m_report.check(m_direction + ", a spot", state().spots.size() == 1 && state() != start);
        tap(".spot-group .two:last-child button");
        m_report.check(m_direction + ", without spots", state().spots.empty());
        tap(".panel-head icon[name=\"down\"], .panel-head icon[name=\"dismiss\"]");
    }

    Application & m_application;
    Script & m_script;
    Fingers m_fingers;
    Report & m_report;
    std::filesystem::path m_folder;
    std::string m_direction;
    model::Point m_tapped{};
    float m_dp;
};
}

void chooseLayouts(Application & application, Script & script, Report & report, const std::filesystem::path & folder)
{
    const auto choose = [&](const char * layout) {
        script.key(SDLK_COMMA, SDL_KMOD_LCTRL);
        script.settle();
        Rml::ElementDocument & dialogs = application.dialogs().document();
        script.click(script.middleOf(dialogs.QuerySelector(".setting[field=\"1\"] .opener")));
        script.settle();
        Rml::ElementList items;
        dialogs.QuerySelectorAll(items, "#menu > div button");
        for (Rml::Element * item : items)
            if (item->GetInnerRML().contains(application.texts()(layout)))
                script.click(script.middleOf(item));
        script.settle();
        script.savePicture(folder / (std::string(layout) + ".jpg"));
        script.key(SDLK_ESCAPE);
        script.settle();
    };
    const auto isForFingers = [&] { return script.find("#editor .names") != nullptr; };
    choose("layout.computer");
    report.check("the layout for the computer", !isForFingers() && application.shared().settings.now().layout == "computer");
    choose("layout.touch");
    report.check("the layout for fingers again", isForFingers() && application.shared().settings.now().layout == "touch");
}

int runTouchTour(Application & application, Script & script, const std::filesystem::path & folder)
{
    constexpr float SCALE = 2.75f;
    Report report;
    std::filesystem::create_directories(folder);
    for (const auto & [direction, size] : {std::pair("sideways", model::Size{1164, 777}), {"upright", model::Size{777, 1164}}})
    {
        application.drawToImage(model::Size{int32_t(size.width * SCALE), int32_t(size.height * SCALE)}, SCALE);
        if (application.isInGallery())
            script.key(SDLK_E);
        script.waitUntil([&] { return application.editor().document() != nullptr && !application.isInGallery(); });
        script.rest();
        Tour(application, script, report, folder, direction, SCALE).run();
    }
    application.drawToImage(model::Size{int32_t(1000 * SCALE), int32_t(560 * SCALE)}, SCALE);
    script.key(SDLK_E);
    script.waitUntil([&] { return application.editor().document() != nullptr && !application.isInGallery(); });
    script.rest();
    Tour(application, script, report, folder, "low", SCALE).scrollCurve();
    script.key(SDLK_G);
    script.settle();
    chooseLayouts(application, script, report, folder);
    report.check("no problem in the documents", application.ui().warnings() == 0, std::to_string(application.ui().warnings()));
    return report.finish();
}
}
