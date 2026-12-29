#include <dev/script.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <core/file_system.h>
#include <core/presets.h>
#include <dev/report.h>
#include <dev/picture_files.h>

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr float EXPOSURE = 1.5f;
constexpr std::string_view JUNK = "PixelLight test, can be deleted ";

class Bursts
{
public:
    Bursts(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    const std::string & nameOf(int photo) const { return gallery().photos()[size_t(photo)].name; }
    std::string current() const { return gallery().current() < 0 ? std::string() : nameOf(gallery().current()); }
    int photo(const std::string & name) const
    {
        const auto & photos = gallery().photos();
        const auto found = std::ranges::find_if(photos, [&](const GalleryPhoto & photo) { return photo.name == name && !photo.is_gone; });
        return found == photos.end() ? -1 : int(found - photos.begin());
    }
    /// Without the endings, in brackets the number that a card shows.
    std::string cards() const
    {
        std::string text;
        for (const int entry : gallery().entries())
        {
            text += (text.empty() ? "" : " ") + stem(entry);
            Rml::Element * card = m_application.ui().gallery().elementOf(entry);
            Rml::Element * number = card ? card->QuerySelector(".group .number") : nullptr;
            if (number && number->IsVisible(true) && number->GetFirstChild())
                text += "(" + number->GetInnerRML() + ")";
        }
        return text;
    }
    /// The photos for which it is true, in the order of their names.
    template <typename Is>
    std::string where(Is is) const
    {
        std::vector<std::string> names;
        for (const int photo : gallery().shown())
            if (is(gallery().photos()[size_t(photo)]))
                names.push_back(stem(photo));
        std::ranges::sort(names);
        std::string text;
        for (const std::string & name : names)
            text += (text.empty() ? "" : " ") + name;
        return text;
    }
    std::string brightened() const
    {
        return where([&](const GalleryPhoto & photo) {
            const core::Document * document = m_application.workspace().find({photo.stamp.path});
            return document && document->state() && document->state()->tone.exposure == EXPOSURE;
        });
    }
    std::string selected() const
    {
        std::string text;
        for (const int photo : gallery().selection())
            text += (text.empty() ? "" : " ") + stem(photo);
        return text;
    }
    std::string bar() const
    {
        Rml::Element * element = m_script.find("#selection .strong");
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    }
    std::string title() const
    {
        Rml::Element * title = m_application.dialogs().document().QuerySelector(".dialog-title");
        return m_application.dialogs().isDialog() && title ? title->GetInnerRML() : std::string();
    }
    std::string notice() const
    {
        const Message notice = m_application.editor().notice();
        return notice ? notice(m_application.texts()) : std::string();
    }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    bool waitFor(const std::function<bool()> & reached) const
    {
        const bool is_reached = m_script.waitUntil(reached);
        m_script.settle();
        return is_reached;
    }
    /// Waits so that it is no double click with the one before.
    void click(int photo, const char * part = "thumbnail") const
    {
        m_application.editor().dismissNotice();
        m_script.runFor(600);
        m_script.settle();
        m_script.click(m_script.middleOf(m_application.ui().gallery().elementOf(photo)->QuerySelector(part)));
        m_script.settle();
    }
    /// From the menu of a photo. False when it is not there.
    bool choose(int photo, const char * item) const
    {
        m_script.rightClick(m_script.middleOf(m_application.ui().gallery().elementOf(photo)));
        m_script.settle();
        Rml::ElementList items;
        m_application.dialogs().document().QuerySelectorAll(items, "#menu button");
        const std::string label = m_application.texts()(item);
        const auto found = std::ranges::find_if(items, [&](Rml::Element * button) { return button->GetInnerRML().contains(label); });
        if (found == items.end())
            return false;
        m_script.click(m_script.middleOf(*found));
        m_script.settle();
        return true;
    }
    void open(const fs::path & folder) const
    {
        m_application.open(folder);
        waitFor([&] {
            return gallery().folder() && isSamePath(*gallery().folder(), folder) && !gallery().isListing() && gallery().unknownCount() == 0;
        });
    }
    void group(bool is_on) const
    {
        gallery().group({.is_on = is_on});
        m_script.settle();
    }
private:
    std::string stem(int photo) const { return nameOf(photo).substr(0, nameOf(photo).rfind('.')); }

    Application & m_application;
    Script & m_script;
};

fs::path largestPhoto(const Gallery & gallery)
{
    const auto size = [](const GalleryPhoto & photo) { return photo.is_gone || photo.isJpeg() ? 0 : photo.stamp.size; };
    return std::ranges::max_element(gallery.photos(), {}, size)->stamp.path;
}

/// A small JPEG, which can go into the recycle bin.
void makePhoto(const fs::path & file, int second)
{
    const model::Size size{60, 40};
    model::Metadata metadata;
    metadata.make = "Canon";
    metadata.model = "Canon EOS 80D";
    metadata.capture_time = model::CaptureTime{std::chrono::local_days(std::chrono::year(2024) / 5 / 10) + std::chrono::hours(12) +
        std::chrono::seconds(second)};
    static_cast<void>(pictureFiles().writeJpeg({size, model::OutputFormat::Rgb8, std::vector<std::byte>(size_t(size.width * size.height * 3), std::byte{90})},
        file, {.metadata = metadata}, model::ExistingFile::Replace));
}

void checkGroups(Application & application, Script & script, Report & report, const Bursts & window)
{
    Gallery & gallery = window.gallery();
    report.check("without the switch each photo has a card", window.cards() == "a b c d e", window.cards());
    window.press(SDLK_B);
    report.check("the key tells that groups are off", !window.notice().empty(), window.notice());
    application.editor().dismissNotice();
    script.settle();
    script.click(script.middleOf(script.find("#group-photos")));
    script.settle();
    report.check("the switch puts a burst on one card with its number", gallery.grouping().is_on && window.cards() == "a(4) e",
        window.cards());
    window.click(gallery.entries()[0]);
    report.check("the bar tells how many photos a selected group has", window.selected() == "a" && window.bar().contains("4"), window.bar());
    window.press(SDLK_RIGHT);
    const std::string next = window.current();
    window.press(SDLK_LEFT);
    report.check("the arrow keys go over the hidden photos", next == "e.CR2" && window.current() == "a.CR2", next);
    window.press(SDLK_B);
    const std::string opened = window.cards();
    window.press(SDLK_RIGHT);
    window.press(SDLK_B);
    report.check("B opens the group, and closes it from any of its photos", opened.starts_with("a(4) b") && window.cards() == "a(4) e" &&
        window.selected() == "a", opened);
    window.click(gallery.entries()[0], ".group");
    const std::string by_click = window.cards(), one = window.selected();
    window.click(gallery.entries()[0], ".group");
    report.check("a click on the number opens it, another one selects all of it", by_click == opened && one == "a" &&
        window.selected() == "a b c d", window.selected());
    window.press(SDLK_B);
    report.check("closing keeps only the photo on top selected", window.cards() == "a(4) e" && window.selected() == "a", window.cards());
    Rml::Element * card = application.ui().gallery().elementOf(gallery.entries()[0]);
    const Rml::Vector2f corner = card->GetAbsoluteOffset(Rml::BoxArea::Border);
    script.startDrag({corner.x - 6.0f, corner.y + 20.0f}, script.middleOf(card));
    script.release(script.middleOf(card));
    script.settle();
    report.check("a frame over a closed group is like a click on it", window.selected() == "a" && window.cards() == "a(4) e" &&
        gallery.selectionWithGroups().size() == 4, window.selected());

    const auto sharpest = [&] {
        Rml::Element * card = application.ui().gallery().elementOf(gallery.entries()[0]);
        return card->QuerySelector(".sharpest")->IsVisible(true);
    };
    const bool was_marked = sharpest();
    const bool is_offered = window.choose(gallery.entries()[0], "menu.find_sharpest");
    report.check("the sharpest photo gets a mark when it was asked for, also when sorted by time", !was_marked && is_offered &&
        window.waitFor([&] { return sharpest(); }) && gallery.unmeasured().size() == 1, std::format("{} not measured", gallery.unmeasured().size()));

    gallery.sort({SortBy::Name, false});
    script.settle();
    const std::string by_name = window.cards();
    const bool is_off = script.find("#group-photos")->IsClassSet("off");
    gallery.sort({SortBy::Time, false});
    script.settle();
    report.check("there are groups only when sorted by time", by_name == "a b c d e" && is_off && window.cards() == "a(4) e", by_name);
}

void checkSettingsOfGroup(Application & application, Script & script, Report & report, const Bursts & window)
{
    Gallery & gallery = window.gallery();
    core::apply(application.workspace(), {gallery.photos()[size_t(window.photo("e.CR2"))].stamp.path}, {{{model::ParamId::exposure, EXPOSURE}}},
        model::ParamId::exposure, core::Actor::User, nullptr);
    window.click(window.photo("e.CR2"));
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    window.click(window.photo("a.CR2"));
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    report.check("settings are pasted to all photos of a closed group, and the notice tells the number", window.brightened() == "a b c d e" &&
        window.notice().contains("4"), window.notice());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("Ctrl+Z takes them back from all", window.brightened() == "e", window.brightened());
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    const std::string repeated = window.brightened();
    window.click(window.photo("a.CR2"));
    window.choose(window.photo("a.CR2"), "menu.reset_settings");
    report.check("the menu resets all of them", repeated == "a b c d e" && window.brightened() == "e", window.brightened());

    window.click(window.photo("a.CR2"));
    window.press(SDLK_V, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    window.press(SDLK_RETURN);
    const std::string chosen = window.brightened();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    const std::string without = window.brightened();
    core::savePreset(application.workspace(), {gallery.photos()[size_t(window.photo("e.CR2"))].stamp.path}, "Check bursts",
        core::usualPresetSettings(), true, nullptr);
    script.settle();
    script.click(script.middleOf(script.find("#selection-presets")));
    script.waitUntil([&] { return application.dialogs().isMenu(); });
    script.settle();
    Rml::ElementList items;
    application.dialogs().document().QuerySelectorAll(items, "#menu button");
    const auto preset = std::ranges::find_if(items, [](Rml::Element * item) { return item->GetInnerRML().contains("Check bursts"); });
    if (preset != items.end())
        script.click(script.middleOf(*preset));
    window.waitFor([&] { return window.brightened() != without; });
    const std::string by_preset = window.brightened();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    core::deletePreset(application.workspace(), "Check bursts", nullptr);
    script.settle();
    report.check("chosen settings and presets go to all of them, and Ctrl+Z takes both back", chosen == "a b c d e" && without == "e" &&
        by_preset == "a b c d e" && window.brightened() == "e", std::format("{} | {} | {}", chosen, by_preset, window.brightened()));

    window.click(window.photo("a.CR2"));
    window.press(SDLK_E, SDL_KMOD_LCTRL);
    const std::string title = window.title();
    window.press(SDLK_ESCAPE);
    report.check("the export has all of them", title == application.texts().counted("export.title", 4), title);

    window.press(SDLK_3);
    window.press(SDLK_P);
    const auto marked = [&] {
        return window.where([](const GalleryPhoto & photo) { return photo.mark.rating == 3 && photo.mark.flag == core::Flag::Picked; });
    };
    report.check("stars and flags go only to the photo on top", marked() == "a", marked());

    window.press(SDLK_SPACE);
    const bool is_large = application.large().isOpen();
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    report.check("in the large view pasting is for the shown photo only", is_large && window.brightened() == "a e", window.brightened());
    window.press(SDLK_RIGHT);
    const std::string next = window.current();
    window.press(SDLK_LEFT);
    window.press(SDLK_B);
    window.press(SDLK_RIGHT);
    const std::string inside = window.current();
    Rml::Element * place = script.find("#large .toggle.group span");
    const std::string place_text = place->IsVisible(true) ? place->GetInnerRML() : std::string();
    window.press(SDLK_5);
    window.press(SDLK_B);
    report.check("there the arrows go over the hidden photos, and B opens and closes the group", next == "e.CR2" && inside == "b.CR2" &&
        place_text == "2 of 4" && window.current() == "a.CR2" && application.large().isOpen(),
        std::format("{}, {} ({}), {}", next, inside, place_text, window.current()));
    window.press(SDLK_ESCAPE);
}

void checkFilesOfGroup(Application & application, Script & script, Report & report, const Bursts & window, const fs::path & folder)
{
    const auto files = [&] {
        std::vector<std::string> names;
        for (const auto & entry : fs::directory_iterator(folder))
            if (entry.path().extension() == ".JPG")
                names.push_back(core::toUtf8(entry.path().stem()).substr(JUNK.size()));
        std::ranges::sort(names);
        std::string text;
        for (const std::string & name : names)
            text += (text.empty() ? "" : " ") + name;
        return text;
    };
    Gallery & gallery = window.gallery();
    report.check("a pause ends a group", gallery.entries().size() == 2 && gallery.shown().size() == 5, window.cards());
    Rml::Element * count = script.find("#gallery .day-heading .count");
    report.check("the heading of the day counts the hidden photos too", count && count->GetInnerRML().contains("5"),
        count ? count->GetInnerRML() : "");

    window.click(gallery.entries()[0]);
    window.press(SDLK_F2);
    const std::string rename_title = window.title();
    script.type("PixelLight test, can be deleted 9");
    script.key(SDLK_RETURN);
    window.waitFor([&] { return files().contains('9'); });
    report.check("only the photo on top gets another name", rename_title == application.texts()("rename.title") && files() == "2 3 4 5 9",
        files());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    window.waitFor([&] { return !files().contains('9'); });
    report.check("Ctrl+Z gives it back", files() == "1 2 3 4 5", files());

    window.click(gallery.entries()[0]);
    window.press(SDLK_DELETE);
    const std::string title = window.title();
    const std::string text = application.dialogs().document().QuerySelector(".dialog-content")->GetInnerRML();
    script.click(script.middleOf(application.dialogs().document().QuerySelector(".dialog-buttons button")));
    window.waitFor([&] { return files() != "1 2 3 4 5" && gallery.shown().size() == 4 && application.isSettled(); });
    report.check("only the photo on top goes into the recycle bin, and the question says so", files() == "2 3 4 5" &&
        title == application.texts().counted("recycle.title", 1) && text.contains(application.texts()("recycle.only_top")), files());
    report.check("the others stay a group", gallery.entries().size() == 2 && gallery.groupOf(gallery.entries()[0]) &&
        gallery.selectedCount() == 1, window.cards());

    window.press(SDLK_A, SDL_KMOD_LCTRL);
    window.press(SDLK_DELETE);
    const std::string all = window.title();
    window.press(SDLK_ESCAPE);
    report.check("Ctrl+A and Delete ask for the visible photos only", all == application.texts().counted("recycle.title", 2) &&
        files() == "2 3 4 5", all);

    window.click(gallery.entries()[0]);
    window.press(SDLK_ESCAPE);
    fs::create_directories(folder / "target");
    application.files().move(application.shared().chosenPhotos(), folder / "target");
    window.waitFor([&] { return files() != "2 3 4 5" && application.isSettled(); });
    report.check("only the photo on top moves to another folder", files() == "3 4 5" &&
        fs::exists(folder / "target" / std::format("{}2.JPG", JUNK)), files());
}
}

void checkBursts(Application & application, Script & script, Report & report)
{
    const Bursts window(application, script);
    Gallery & gallery = window.gallery();
    const fs::path root = *gallery.folder(), folder = root / "burst check", files = folder / "files";
    const PhotoSort sorting = gallery.sorting();
    const PhotoGrouping grouping = gallery.grouping();
    const fs::path source = largestPhoto(gallery);
    const auto other = std::ranges::find_if(gallery.photos(), [&](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone && !photo.isJpeg() && photo.capture_time > gallery.photos()[size_t(window.photo(
            core::toUtf8(source.filename())))].capture_time;
    });
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(files);
    const bool is_last = other == gallery.photos().end();
    report.check("the folder has two photos of other times", !is_last);
    if (is_last)
        return;
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    fs::copy_file(other->stamp.path, folder / "e.CR2");
    for (int i = 0; i < 5; ++i)
        makePhoto(files / std::format("{}{}.JPG", JUNK, i + 1), i < 4 ? i : 60);
    SDL_SetWindowSize(application.window(), 1200, 800);
    SDL_SyncWindow(application.window());
    window.group(false);
    gallery.sort({SortBy::Time, false});
    window.open(folder);
    script.goToFirstPhoto();
    checkGroups(application, script, report, window);
    checkSettingsOfGroup(application, script, report, window);
    window.open(files);
    script.goToFirstPhoto();
    checkFilesOfGroup(application, script, report, window, files);
    application.editor().dismissNotice();
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    window.open(root);
    gallery.sort(sorting);
    window.group(grouping.is_on);
    fs::remove_all(folder, ignored);
}

void showBursts(Application & application, Script & script, const std::string & name, const std::function<void(const std::string &)> & save)
{
    const Bursts window(application, script);
    Gallery & gallery = window.gallery();
    gallery.sort({SortBy::Time, false});
    window.group(false);
    save("groups_off_" + name);
    window.group(true);
    const auto grouped = std::ranges::find_if(gallery.entries(), [&](int photo) { return gallery.groupOf(photo) != nullptr; });
    if (grouped == gallery.entries().end())
        return;
    gallery.select(*grouped);
    application.ui().gallery().showCursor();
    script.settle();
    save("groups_closed_" + name);
    script.move(script.middleOf(application.ui().gallery().elementOf(gallery.current())->QuerySelector(".group")));
    script.runFor(900);
    save("groups_number_tip_" + name);
    window.press(SDLK_DELETE);
    save("groups_recycle_" + name);
    window.press(SDLK_ESCAPE);
    script.rightClick(script.middleOf(application.ui().gallery().elementOf(gallery.current())));
    script.settle();
    save("groups_menu_" + name);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_SPACE);
    save("groups_large_closed_" + name);
    window.press(SDLK_B);
    window.press(SDLK_RIGHT);
    save("groups_large_open_" + name);
    window.press(SDLK_ESCAPE);
    if (window.choose(gallery.current(), "menu.find_sharpest"))
        window.waitFor([&] { return gallery.unmeasured(gallery.groupOf(gallery.current())->photos).empty(); });
    script.key(SDLK_ESCAPE);
    save("groups_open_" + name);
    window.press(SDLK_B);
}
}
