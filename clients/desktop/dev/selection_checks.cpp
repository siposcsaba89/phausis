#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <core/file_system.h>
#include <core/presets.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr float EXPOSURE = 1.5f;

class Selecting
{
public:
    Selecting(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    int at(int position) const { return gallery().shown().at(size_t(position)); }
    fs::path fileAt(int position) const { return gallery().photos()[size_t(at(position))].stamp.path; }
    Rml::Element * card(int position) const { return m_application.ui().gallery().elementOf(at(position)); }
    /// The middle of the part that is not below the bar. A notice could cover it, so that is closed.
    model::Point onCard(int position) const
    {
        m_application.editor().dismissNotice();
        m_script.settle();
        Rml::Element * element = card(position), * grid = m_script.find("#gallery");
        const float top = element->GetAbsoluteTop(), bottom = top + element->GetOffsetHeight();
        const float grid_top = grid->GetAbsoluteTop(), grid_bottom = grid_top + grid->GetOffsetHeight();
        return {m_script.middleOf(element).x, (std::max(top, grid_top) + std::min(bottom, grid_bottom)) * 0.5f};
    }
    void click(int position, SDL_Keymod modifiers) const
    {
        m_script.click(onCard(position), modifiers);
        m_script.settle();
    }
    /// It is there only while the pointer is over the photo.
    model::Point tick(int position) const
    {
        m_script.move(onCard(position));
        m_script.settle();
        return m_script.middleOf(card(position)->QuerySelector(".tick"));
    }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    std::string positions() const
    {
        std::string text;
        for (const int photo : gallery().selection())
            text += std::to_string(gallery().positionOf(photo));
        return text;
    }
    std::string notice() const
    {
        const Message notice = m_application.editor().notice();
        return notice ? notice(m_application.texts()) : std::string();
    }
    std::string bar() const
    {
        Rml::Element * element = m_script.find("#selection .strong");
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    }
    const core::Document & document(int position) const { return *m_application.workspace().find({fileAt(position)}); }
    float exposure(int position) const { return document(position).state()->tone.exposure; }
    size_t steps(int position) const { return document(position).history().position(); }
    Rml::ElementList buttons() const
    {
        Rml::ElementList all;
        Dialogs & dialogs = m_application.dialogs();
        dialogs.document().QuerySelectorAll(all, dialogs.isMenu() ? "#menu button" : ".dialog-buttons button");
        return all;
    }
private:
    Application & m_application;
    Script & m_script;
};

void openFolder(Application & application, Script & script, const fs::path & folder)
{
    application.open(folder);
    script.waitUntil([&] {
        return application.gallery().folder() && isSamePath(*application.gallery().folder(), folder) &&
            !application.gallery().isListing();
    });
    script.settle();
    application.gallery().sort({SortBy::Name, false});
    script.settle();
}

void checkSelecting(Application & application, Script & script, Report & report, const Selecting & window)
{
    Gallery & gallery = application.gallery();
    script.goToFirstPhoto();
    window.click(2, SDL_KMOD_NONE);
    script.settle();
    report.check("a click selects a photo and does not open it", window.positions() == "2" && application.isInGallery());
    script.goToFirstPhoto();
    const model::Point place = script.middleOf(window.card(3));
    window.click(2, SDL_KMOD_LCTRL);
    window.click(3, SDL_KMOD_LCTRL);
    const std::string added = window.positions();
    const std::string bar = window.bar();
    window.click(2, SDL_KMOD_LCTRL);
    const model::Point same_place = script.middleOf(window.card(3));
    report.check("Ctrl+click adds and removes a photo, and a bar shows the number", added == "023" && !bar.empty() &&
        window.positions() == "03" && application.isInGallery(), bar);
    report.check("the bar does not move the photos", place.x == same_place.x && place.y == same_place.y);
    window.click(1, SDL_KMOD_LSHIFT);
    const std::string range = window.positions();
    window.click(3, SDL_KMOD_LSHIFT);
    report.check("Shift+click selects a range", range == "12" && window.positions() == "23", range);

    window.press(SDLK_ESCAPE);
    const bool cleared = window.positions() == "3" && window.bar().empty();
    script.goToFirstPhoto();
    script.click(window.tick(1));
    script.settle();
    report.check("Esc clears the selection, and the check mark selects without the keyboard", cleared &&
        window.positions() == "01" && application.isInGallery());
    script.goToFirstPhoto();
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    const std::string by_keys = window.positions();
    window.press(SDLK_LEFT, SDL_KMOD_LSHIFT);
    report.check("Shift+arrows extend the selection and make it smaller", by_keys == "012" && window.positions() == "01");
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    const std::vector<int> all = gallery.selection();
    gallery.sort({SortBy::Name, true});
    script.settle();
    const bool sorted = gallery.selectedCount() == all.size() && gallery.current() == all[1];
    gallery.sort({SortBy::Name, false});
    gallery.search("a");
    script.settle();
    const std::string found = window.positions();
    gallery.search({});
    script.settle();
    report.check("Ctrl+A selects all, sorting keeps them and a search leaves only what it finds", all.size() == 5 &&
        sorted && found == "0" && window.positions() == "0", found);
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    application.explorer().toggleInfo();
    script.settle();
    report.check("the photo data shows the number too", script.find("#info .several")->IsVisible(true));
    application.explorer().toggleInfo();
    script.settle();
    const int frames = application.framesDrawn();
    script.runFor(2000);
    report.check("a selection draws nothing", application.framesDrawn() == frames);
}

void checkFrame(Application & application, Script & script, Report & report, const Selecting & window)
{
    Gallery & gallery = application.gallery();
    window.click(4, SDL_KMOD_NONE);
    script.settle();
    const auto corner = [&](int position) {
        const Rml::Vector2f place = window.card(position)->GetAbsoluteOffset(Rml::BoxArea::Border);
        return model::Point{place.x - 6.0f, place.y + 20.0f};
    };
    const model::Point start = corner(0), first = script.middleOf(window.card(0)), second = script.middleOf(window.card(1));
    script.startDrag(start, second);
    const std::string two = window.positions();
    const bool is_drawn = script.find(".drag-frame")->IsVisible(true);
    script.move(first, true);
    script.settle();
    const std::string one = window.positions();
    script.release(first);
    script.settle();
    report.check("a frame between the photos selects what it touches, and gets smaller again", two == "01" && one == "0" && is_drawn &&
        window.positions() == "0" && !script.find(".cells .drag-frame"), two + " " + one);
    script.startDrag(corner(2), script.middleOf(window.card(2)), SDL_KMOD_LCTRL);
    const std::string added = window.positions();
    window.press(SDLK_ESCAPE);
    const std::string cancelled = window.positions();
    script.release(second);
    script.settle();
    report.check("with Ctrl it adds, and Esc brings the old selection back", added == "02" && cancelled == "0" && window.positions() == "0",
        added + " " + cancelled);
    script.click(start);
    script.settle();
    report.check("a click between the photos changes nothing", window.positions() == "0");
    gallery.visitTile(0);
    script.settle();
    Rml::Element * tile = application.ui().gallery().elementOfTile(0);
    const Rml::Vector2f place = tile->GetAbsoluteOffset(Rml::BoxArea::Border);
    script.startDrag({place.x - 6.0f, place.y + 20.0f}, script.middleOf(tile));
    const bool keeps_tile = gallery.currentTile() == 0 && gallery.selectedCount() == 0;
    script.release(script.middleOf(window.card(1)));
    script.settle();
    report.check("a folder is not selected by it", keeps_tile && window.positions() == "01" && gallery.currentTile() < 0, window.positions());
    script.finger(SDL_EVENT_FINGER_DOWN, 1, start);
    script.finger(SDL_EVENT_FINGER_MOTION, 1, {second.x, second.y + 60.0f});
    script.settle();
    const bool draws = script.find(".cells .drag-frame");
    script.finger(SDL_EVENT_FINGER_UP, 1, {second.x, second.y + 60.0f});
    script.settle();
    report.check("a finger draws no frame", !draws && window.positions() == "01");
}

void checkFrameOverMany(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    script.goToFirstPhoto();
    script.runFor(500);
    script.settle();
    Rml::Element * grid = script.find("#gallery");
    const auto placeOf = [&](int position) {
        return application.ui().gallery().elementOf(gallery.entries()[size_t(position)])->GetAbsoluteOffset(Rml::BoxArea::Border);
    };
    const model::Point start{placeOf(0).x - 6.0f, placeOf(0).y + 20.0f};
    const model::Point below{script.middleOf(grid).x, grid->GetAbsoluteTop() + grid->GetOffsetHeight() + 60.0f};
    script.press(start);
    script.move(below, true);
    const int frames = application.framesDrawn();
    double longest = 0.0;
    for (const double end = double(SDL_GetTicks()) + 3000.0; double(SDL_GetTicks()) < end;)
    {
        const auto step = std::chrono::steady_clock::now();
        application.step(std::chrono::duration<double, std::milli>(20.0));
        longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - step).count());
    }
    const float scrolled = grid->GetScrollTop();
    const size_t selected = gallery.selectedCount();
    const bool starts_there = gallery.isSelected(gallery.entries()[0]) && gallery.current() == gallery.entries()[0];
    script.move(script.middleOf(grid), true);
    script.settle();
    const float rested = grid->GetScrollTop();
    script.runFor(200);
    const bool stops = grid->GetScrollTop() == rested;
    script.keyDown(SDLK_ESCAPE);
    script.keyUp(SDLK_ESCAPE);
    script.release(script.middleOf(grid));
    script.settle();
    report.check("below the edge the grid scrolls, and the frame selects also what is out of sight", scrolled > 2000.0f && selected > 50 &&
        starts_there && stops && gallery.selectedCount() == 1 && longest < 100.0, std::format("{:.0f} pixels, {} photos, {} frames, longest step {:.0f} ms",
        scrolled, selected, application.framesDrawn() - frames, longest));
}

void checkSettings(Application & application, Script & script, Report & report, const Selecting & window, bool has_other_camera)
{
    Editor & editor = application.editor();
    script.goToFirstPhoto();
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    report.check("pasting before copying is explained", !window.notice().empty(), window.notice());
    window.press(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    editor.set(model::ParamId::exposure, EXPOSURE);
    window.press(SDLK_C);
    script.press(script.onCrop(0.0f, 0.0f));
    script.move(script.onCrop(0.3f, 0.2f), true);
    script.release(script.onCrop(0.3f, 0.2f));
    script.settle();
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    report.check("Ctrl+C keeps the unfinished crop", application.tool() == Tool::None && window.steps(0) == 2,
        window.notice());
    editor.set(model::ParamId::exposure, -1.0f);
    window.press(SDLK_G);
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    const bool has_crop = window.document(1).state()->framing.crop.width < 1.0f;
    bool everywhere = true;
    for (int position = 0; position < 4; ++position)
        everywhere &= window.exposure(position) == EXPOSURE;
    report.check("Ctrl+V pastes the settings as they were copied, without the crop", everywhere && !has_crop, window.notice());
    if (has_other_camera)
        report.check("the profile stays with its camera, and that is told", window.exposure(4) == EXPOSURE &&
            window.notice().contains("rofile"));

    window.press(SDLK_V, SDL_KMOD_LCTRL);
    report.check("pasting the same settings again changes nothing and says so", window.notice().contains("already"),
        window.notice());
    editor.dismissNotice();
    core::apply(application.workspace(), {window.fileAt(2)}, {{{model::ParamId::shadows, 20.0f}}}, model::ParamId::shadows,
        core::Actor::User, nullptr);
    script.settle();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("Ctrl+Z takes back the whole change except where the photo was changed since", window.exposure(0) == -1.0f &&
        window.exposure(1) == 0.0f && window.exposure(2) == EXPOSURE && window.exposure(3) == 0.0f, window.notice());
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    report.check("Ctrl+Y repeats it", window.exposure(0) == EXPOSURE && window.exposure(1) == EXPOSURE &&
        window.exposure(3) == EXPOSURE, window.notice());

    window.press(SDLK_V, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    Rml::ElementList switches;
    application.dialogs().document().QuerySelectorAll(switches, ".switch");
    const auto on = std::ranges::count_if(switches, [](Rml::Element * element) { return element->IsClassSet("on"); });
    script.click(script.middleOf(switches.at(17)));
    script.settle();
    const bool turned_on = switches.at(17)->IsClassSet("on");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("Ctrl+Shift+V asks which settings, and the crop can be chosen", switches.size() == 21 && on == 17 && turned_on &&
        !application.dialogs().isOpen() && window.document(1).state()->framing.crop.width < 1.0f, std::format("{} of {}", on,
        switches.size()));

    script.goToFirstPhoto();
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    script.rightClick(window.onCard(0));
    script.settle();
    const bool for_all = window.positions() == "01" && window.buttons().size() == 17;
    script.click(script.middleOf(script.menuItem("menu.reset_settings")));
    script.settle();
    report.check("the menu resets all selected photos", for_all && window.exposure(0) == 0.0f &&
        window.exposure(1) == 0.0f && window.exposure(3) == EXPOSURE, window.notice());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    script.rightClick(window.onCard(3));
    script.settle();
    const bool only_this = window.positions() == "3";
    window.press(SDLK_ESCAPE);
    report.check("the menu of another photo is only for that one", only_this && window.exposure(0) == EXPOSURE);

    core::savePreset(application.workspace(), {window.fileAt(3)}, "Check many", core::usualPresetSettings(), true, nullptr);
    script.settle();
    script.goToFirstPhoto();
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    core::reset(application.workspace(), {window.fileAt(0)}, {model::ParamId::exposure}, core::Actor::User, nullptr);
    core::reset(application.workspace(), {window.fileAt(1)}, {model::ParamId::exposure}, core::Actor::User, nullptr);
    script.settle();
    script.click(script.middleOf(script.find("#selection-presets")));
    script.waitUntil([&] { return application.dialogs().isMenu(); });
    script.settle();
    const Rml::ElementList presets = window.buttons();
    const auto in_list = std::ranges::find_if(presets, [](Rml::Element * button) {
        return button->QuerySelector(".name")->GetInnerRML() == "Check many";
    });
    script.click(script.middleOf(*in_list));
    script.waitUntil([&] { return window.exposure(1) == EXPOSURE; });
    script.settle();
    const bool applied = window.exposure(0) == EXPOSURE && window.exposure(1) == EXPOSURE;
    const std::string applied_notice = window.notice();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("a preset goes to all selected photos, and Ctrl+Z takes back all", applied && window.exposure(0) == 0.0f &&
        window.exposure(1) == 0.0f, applied_notice);
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    core::deletePreset(application.workspace(), "Check many", nullptr);
    script.settle();
    window.click(3, SDL_KMOD_NONE);

    window.press(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    editor.resetAll();
    script.settle();
    const size_t steps = window.steps(3);
    script.rightClick(script.middleOf(script.find("#photo")));
    script.settle();
    const size_t items = window.buttons().size();
    script.click(script.middleOf(script.menuItem("menu.paste_settings")));
    script.settle();
    const bool pasted = window.exposure(3) == EXPOSURE && window.steps(3) == steps + 1;
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("in the editor the menu pastes to the open photo and Ctrl+Z is its own undo", items == 14 && pasted &&
        window.exposure(3) == 0.0f && window.exposure(1) == EXPOSURE);
    window.press(SDLK_G);
}

void openRenaming(Script & script, const Selecting & window, const char * place)
{
    window.press(SDLK_F2);
    script.type(place);
    script.settle();
}

void chooseCounter(Application & application, Script & script)
{
    script.click(script.middleOf(application.dialogs().document().QuerySelector(".setting[field=\"2\"] .opener")));
    script.settle();
    script.click(script.middleOf(application.dialogs().document().QuerySelector("#menu > div:nth-child(2) button")));
    script.settle();
}

void checkRenaming(Application & application, Script & script, Report & report, const Selecting & window, const fs::path & folder)
{
    const auto text = [&](const char * selector) {
        Rml::Element * element = application.dialogs().document().QuerySelector(selector);
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    };
    const std::vector<int> photos = window.gallery().shown();
    const auto file_of = [&](int i) { return window.gallery().photos()[size_t(photos[size_t(i)])].stamp.path; };
    const auto name_of = [&](int i) { return core::toUtf8(file_of(i).stem()); };
    const auto saved_step = [&] {
        std::ifstream edit(fs::path(file_of(1)) += ".pixellight.json");
        const std::string content(std::istreambuf_iterator<char>(edit), {});
        const size_t start = content.find("\"position\": ");
        return start == content.npos ? -1 : std::stoi(content.substr(start + 12));
    };
    script.goToFirstPhoto();
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    core::apply(application.workspace(), {window.fileAt(1)}, {{{model::ParamId::shadows, 33.0f}}}, model::ParamId::shadows,
        core::Actor::User, nullptr);
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    const std::string selected = window.positions();
    openRenaming(script, window, "\u0150rs\u00E9g");
    report.check("F2 for several photos explains names that cannot be made", !text(".dialog-problem").empty() &&
        window.buttons().at(0)->IsClassSet("off"), text(".dialog-problem"));
    chooseCounter(application, script);
    const std::string first = text(".list-row .new");
    report.check("the new names are shown before", first.contains("\u0150rs\u00E9g_1.") && fs::exists(folder / "a.CR2"), first);
    script.key(SDLK_ESCAPE);
    script.settle();
    openRenaming(script, window, "\u0150rs\u00E9g");
    chooseCounter(application, script);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !fs::exists(folder / "a.CR2") && application.isSettled(); });
    script.settle();
    report.check("all photos get their names and stay selected", first == name_of(0) + ".CR2" &&
        name_of(3).ends_with("_4") && window.positions() == selected && !application.dialogs().isOpen(), window.notice());
    const int pasted = saved_step();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return application.isSettled(); });
    const bool names_first = name_of(0) == "a" && name_of(3) == "d" && saved_step() == pasted;
    const std::string notice = window.notice();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return application.isSettled() && saved_step() == pasted - 1; });
    report.check("Ctrl+Z takes back first the names and then the settings", names_first && name_of(0) == "a" &&
        saved_step() == pasted - 1 && window.positions() == selected, std::format("{} / step {} of {}", notice, saved_step(), pasted));
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return application.isSettled() && saved_step() == pasted; });
    const bool repeated = name_of(0) != "a" && saved_step() == pasted;
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return application.isSettled(); });
    report.check("Ctrl+Y repeats both", repeated && name_of(0) == "a", std::format("{} / step {}", window.notice(), saved_step()));
}

void checkGroupFiles(Application & application, Script & script, Report & report, const Selecting & window, const fs::path & folder)
{
    const Texts & texts = application.texts();
    script.goToFirstPhoto();
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    script.click(script.middleOf(script.find("#selection icon[name=\"export\"]")));
    script.settle();
    const auto title = [&] { return application.dialogs().document().QuerySelector(".dialog-title")->GetInnerRML(); };
    const bool exports = application.dialogs().isDialog() && title() == texts.counted("export.title", 2);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_DELETE);
    const bool recycles = application.dialogs().isDialog() && title() == texts.counted("recycle.title", 2);
    window.press(SDLK_ESCAPE);
    report.check("exporting and recycling are for all selected photos", exports && recycles &&
        window.positions() == "01");
    const fs::path first = window.fileAt(0), second = window.fileAt(1);
    const int next = window.at(2);
    application.files().move(application.shared().chosenPhotos(), folder / "target");
    report.check("moving works for several photos, and the next one is current", script.waitUntil([&] {
        return fs::exists(folder / "target" / first.filename()) && fs::exists(folder / "target" / second.filename()) &&
            !application.dialogs().isOpen() && application.gallery().count() == 3;
    }) && !fs::exists(first) && application.gallery().current() == next && application.gallery().selectedCount() == 1,
        window.notice());
    script.settle();
}

void checkManyPhotos(Application & application, Script & script, Report & report, const fs::path & folder)
{
    constexpr int COUNT = 5000;
    fs::create_directories(folder);
    for (int i = 0; i < COUNT; ++i)
        std::ofstream(folder / std::format("{:04}.CR2", i)) << i;
    application.open(folder);
    script.waitUntil([&] { return application.gallery().count() == COUNT && !application.gallery().isListing(); }, 60000.0);
    script.waitUntil([&] { return application.isSettled(); }, 60000.0);
    const auto start = std::chrono::steady_clock::now();
    const int frames = application.framesDrawn();
    script.key(SDLK_A, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return application.framesDrawn() > frames; });
    const double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    report.check("selecting 5,000 photos does not stall", application.gallery().selectedCount() == COUNT && time < 100.0,
        std::format("{:.0f} ms until it is on the screen", time));

    checkFrameOverMany(application, script, report);
    script.key(SDLK_A, SDL_KMOD_LCTRL);
    script.settle();
    script.key(SDLK_F2);
    script.waitUntil([&] { return application.dialogs().document().QuerySelector(".list-row") != nullptr; }, 60000.0);
    script.settle();
    script.click(script.middleOf(application.dialogs().document().QuerySelector(".setting .switch")));
    script.settle();
    Rml::ElementDocument & dialog = application.dialogs().document();
    script.click(script.middleOf(dialog.QuerySelector(".setting-text.long input")));
    script.settle();
    const auto typed = std::chrono::steady_clock::now();
    const int before = application.framesDrawn();
    script.type("x");
    script.waitUntil([&] { return application.framesDrawn() > before; });
    const double typing = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - typed).count();
    const std::string first = dialog.QuerySelector(".list-row .new")->GetInnerRML();
    for (int i = 0; i < 700; ++i)
        script.key(SDLK_PAGEDOWN);
    script.settle();
    Rml::ElementList rows;
    dialog.QuerySelectorAll(rows, ".list-row .new");
    report.check("5,000 new names are shown after each key and can be scrolled", first == "x_0001.CR2" && !rows.empty() &&
        rows.back()->GetInnerRML() == "x_5000.CR2" && rows.size() < 50 && typing < 100.0,
        std::format("{:.0f} ms after a key, {} rows, from {} to {}", typing, rows.size(), first,
            rows.empty() ? "" : rows.back()->GetInnerRML()));
    script.key(SDLK_ESCAPE);
    script.settle();
}
}

void checkSelection(Application & application, Script & script, Report & report)
{
    const fs::path root = *application.gallery().folder();
    const fs::path folder = root / "selection check", many = root / "many photos";
    const PhotoSort sorting = application.gallery().sorting();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path source = std::ranges::find_if(application.gallery().photos(), [&](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    fs::create_directories(folder / "target");
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    const fs::path other = root / "tiny" / "small.dng";
    const bool has_other_camera = fs::exists(other);
    fs::copy_file(has_other_camera ? other : source, folder / (has_other_camera ? "e.dng" : "e.CR2"));
    SDL_SetWindowSize(application.window(), 1100, 700);
    SDL_SyncWindow(application.window());
    const float width = application.ui().gallery().cellWidth();
    application.ui().gallery().setCellWidth(GalleryView::SMALLEST_CELL);
    openFolder(application, script, folder);
    const Selecting window(application, script);
    checkSelecting(application, script, report, window);
    checkFrame(application, script, report, window);
    checkSettings(application, script, report, window, has_other_camera);
    checkRenaming(application, script, report, window, folder);
    checkGroupFiles(application, script, report, window, folder);
    checkManyPhotos(application, script, report, many);
    application.editor().dismissNotice();
    openFolder(application, script, root);
    application.gallery().sort(sorting);
    application.ui().gallery().setCellWidth(width);
    fs::remove_all(folder, ignored);
    fs::remove_all(many, ignored);
}

void showSelection(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    const Selecting window(application, script);
    script.goToFirstPhoto();
    while (window.gallery().photos()[size_t(window.gallery().current())].stamp.size < 1'000'000)
        window.press(SDLK_RIGHT);
    const int photo = window.gallery().current();
    core::apply(application.workspace(), {window.gallery().photos()[size_t(photo)].stamp.path},
        {{{model::ParamId::shadows, 20.0f}}}, model::ParamId::shadows, core::Actor::User, nullptr);
    script.settle();
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    save("copied_" + name);
    application.editor().dismissNotice();
    script.move(window.tick(std::min(window.gallery().positionOf(window.gallery().current()) + 1,
        int(window.gallery().shown().size()) - 1)));
    script.runFor(900);
    save("select_hover_" + name);
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    script.move(script.middleOf(script.find("#selection icon[name=\"paste\"]")));
    script.runFor(900);
    save("selected_" + name);
    window.press(SDLK_I);
    save("selected_info_" + name);
    window.press(SDLK_I);
    script.rightClick(script.middleOf(application.ui().gallery().elementOf(window.gallery().current())));
    script.settle();
    save("selected_menu_" + name);
    window.press(SDLK_ESCAPE);
    openRenaming(script, window, "Balatonf\u00FCred");
    save("rename_group_" + name);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    openRenaming(script, window, "Balatonf\u00FCred");
    save("rename_problems_" + name);
    chooseCounter(application, script);
    save("rename_counter_" + name);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_V, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    save("paste_dialog_" + name);
    window.press(SDLK_RETURN);
    save("pasted_" + name);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    save("undone_" + name);
    application.editor().dismissNotice();
    window.press(SDLK_ESCAPE);
}
}
