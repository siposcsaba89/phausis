#include <dev/script.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <core/file_system.h>
#include <dev/report.h>

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr const char * JUNK[] = {"PixelLight test, can be deleted 1.CR2", "PixelLight test, can be deleted 2.CR2",
    "PixelLight test, can be deleted 3.JPG"};

class LargeWindow
{
public:
    LargeWindow(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    bool isOpen() const { return m_application.large().isOpen(); }
    const GalleryPhoto & shown() const { return gallery().photos()[size_t(gallery().current())]; }
    bool shows(const std::string & name) const
    {
        return isOpen() && gallery().current() >= 0 && shown().name == name && m_script.find("#large .name")->GetInnerRML() == name;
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
    void open(const fs::path & folder) const
    {
        m_application.open(folder);
        waitFor([&] { return gallery().folder() && isSamePath(*gallery().folder(), folder) && !gallery().isListing(); });
    }
    std::string edited() const
    {
        std::string text;
        for (const int photo : gallery().shown())
            text += gallery().photos()[size_t(photo)].is_edited ? 'e' : '-';
        return text;
    }
    std::string title() const
    {
        Rml::Element * title = m_application.dialogs().document().QuerySelector(".dialog-title");
        return m_application.dialogs().isDialog() && title ? title->GetInnerRML() : std::string();
    }
    size_t menuItems() const
    {
        Rml::ElementList items;
        m_application.dialogs().document().QuerySelectorAll(items, "#menu button");
        return m_application.dialogs().isMenu() ? items.size() : 0;
    }
    void brighten(const fs::path & photo, float exposure) const
    {
        const model::EditPatch patch{{{model::ParamId::exposure, exposure}}};
        bool is_done = false;
        m_application.workspace().submit({{photo}}, [&](core::Command & command) {
            command.finish(command.document().apply(patch, core::actionOf(patch), core::Actor::User).transform(
                [](const core::CommitResult &) { return core::CommandResult{true}; }));
        }, [&](const auto &) { is_done = true; });
        waitFor([&] { return is_done; });
    }
    void recycle() const
    {
        press(SDLK_DELETE);
        m_script.click(m_script.middleOf(m_application.dialogs().document().QuerySelector(".dialog-buttons button")));
        m_script.settle();
    }
private:
    Application & m_application;
    Script & m_script;
};

void checkNames(Application & application, Script & script, Report & report, const LargeWindow & window, const fs::path & folder)
{
    Gallery & gallery = window.gallery();
    const std::vector<int> order = gallery.shown();
    window.press(SDLK_F2);
    const bool asks = application.dialogs().isDialog();
    window.press(SDLK_ESCAPE);
    report.check("Escape closes the dialog and not the view", asks && !application.dialogs().isOpen() && window.shows("a.CR2"));
    window.press(SDLK_F2);
    script.type("z");
    script.key(SDLK_RETURN);
    window.waitFor([&] { return !application.dialogs().isOpen() && window.shown().name == "z.CR2"; });
    report.check("a renamed photo stays shown, in its place", window.shows("z.CR2") && gallery.shown() == order &&
        application.large().showsPreview() && fs::exists(folder / "z.CR2") && fs::exists(folder / "b.CR2"), window.shown().name);
    window.press(SDLK_RIGHT);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    window.waitFor([&] { return window.shown().name == "a.CR2"; });
    report.check("Ctrl+Z goes to it and takes the name back", window.shows("a.CR2") && fs::exists(folder / "a.CR2"), window.shown().name);
}

void checkSettings(Application & application, Script & script, Report & report, const LargeWindow & window, const fs::path & folder)
{
    window.brighten(folder / "b.CR2", 1.0f);
    window.press(SDLK_RIGHT);
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    window.press(SDLK_LEFT);
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    const auto is_rendered = [&] { return window.shown().is_edited && application.large().showsRendered(); };
    window.waitFor(is_rendered);
    report.check("pasted settings go only to the shown photo, which is rendered", window.shows("a.CR2") && window.edited() == "ee---" &&
        is_rendered(), window.edited());

    window.press(SDLK_F2);
    script.type("z");
    script.key(SDLK_RETURN);
    window.waitFor([&] { return window.shown().name == "z.CR2"; });
    const int version = window.shown().version;
    window.brighten(folder / "b.CR2", 2.0f);
    window.press(SDLK_RIGHT);
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    window.press(SDLK_LEFT);
    window.press(SDLK_V, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    const std::string title = window.title();
    script.key(SDLK_RETURN);
    window.waitFor([&] { return window.shown().version > version && is_rendered(); });
    report.check("so do chosen ones, also after a new name", window.shows("z.CR2") && title.contains("photo") && !title.contains("photos") &&
        window.shown().version > version && is_rendered(), title);
    window.press(SDLK_RIGHT);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    window.waitFor([&] { return window.shown().version > version + 1 && is_rendered(); });
    report.check("Ctrl+Z goes to it and takes them back", window.shows("z.CR2") && window.shown().version > version + 1 && is_rendered());
}

void checkMenu(Application & application, Script & script, Report & report, const LargeWindow & window)
{
    script.rightClick(script.middleOf(script.find("#large-photo")));
    script.settle();
    const size_t items = window.menuItems();
    window.press(SDLK_ESCAPE);
    const bool stays = window.shows("z.CR2") && !application.dialogs().isOpen() && application.large().view().isFit();
    window.press(SDLK_F10, SDL_KMOD_LSHIFT);
    report.check("a right click and the key open the menu, and Escape closes only that", items == 15 && stays && window.menuItems() == items,
        std::format("{} items", items));
    window.press(SDLK_ESCAPE);
    window.press(SDLK_E, SDL_KMOD_LCTRL);
    const std::string title = window.title();
    window.press(SDLK_ESCAPE);
    report.check("the export has only this photo", !title.empty() && !title.contains("photos") && window.isOpen(), title);
}

void checkDelete(Application & application, Script & script, Report & report, const LargeWindow & window, const fs::path & folder)
{
    window.press(SDLK_END);
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    const Message notice = application.editor().notice();
    report.check("nothing is pasted to a JPEG", window.shows(JUNK[2]) && window.edited() == "ee---" && notice,
        notice ? notice(application.texts()) : "");
    window.press(SDLK_DELETE);
    const bool asks = application.dialogs().isDialog();
    window.press(SDLK_RETURN);
    report.check("Delete asks, and Enter means no", asks && !application.dialogs().isOpen() && fs::exists(folder / JUNK[2]) &&
        window.shows(JUNK[2]));
    window.recycle();
    window.waitFor([&] { return !fs::exists(folder / JUNK[2]) && window.shown().name != JUNK[2]; });
    report.check("after the last photo the one before it is shown", window.shows(JUNK[1]) && !fs::exists(folder / JUNK[2]) &&
        fs::exists(folder / JUNK[1]), window.shown().name);
    window.press(SDLK_LEFT);
    window.recycle();
    window.waitFor([&] { return !fs::exists(folder / JUNK[0]) && window.shown().name != JUNK[0]; });
    report.check("otherwise the next one", window.shows(JUNK[1]) && !fs::exists(folder / JUNK[0]) && fs::exists(folder / JUNK[1]),
        window.shown().name);
    window.press(SDLK_ESCAPE);

    const fs::path single = folder / "single";
    window.open(single);
    script.goToFirstPhoto();
    window.press(SDLK_SPACE);
    const bool was_open = window.isOpen();
    window.recycle();
    window.waitFor([&] { return !window.isOpen(); });
    report.check("the view closes with the last photo", was_open && !window.isOpen() && application.isInGallery() &&
        window.gallery().shown().empty() && fs::is_empty(single));
}
}

void checkLargeFiles(Application & application, Script & script, Report & report)
{
    const LargeWindow window(application, script);
    Gallery & gallery = window.gallery();
    const fs::path root = *gallery.folder(), folder = root / "large files check";
    const PhotoSort sorting = gallery.sorting();
    const fs::path source = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder / "single");
    for (const char * name : {"a.CR2", "b.CR2"})
        fs::copy_file(source, folder / name);
    for (const char * name : JUNK)
        std::ofstream(folder / name) << "test";
    if (const fs::path jpeg = root / "pairs" / "lone_1.JPG"; fs::exists(jpeg))
        fs::copy_file(jpeg, folder / JUNK[2], fs::copy_options::overwrite_existing);
    std::ofstream(folder / "single" / JUNK[0]) << "test";
    SDL_SetWindowSize(application.window(), 900, 700);
    SDL_SyncWindow(application.window());
    window.open(folder);
    gallery.sort({SortBy::Name, false});
    gallery.select(gallery.shown()[0]);
    gallery.selectAll();
    window.press(SDLK_SPACE);
    checkNames(application, script, report, window, folder);
    checkSettings(application, script, report, window, folder);
    checkMenu(application, script, report, window);
    checkDelete(application, script, report, window, folder);
    application.editor().dismissNotice();
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    window.open(root);
    gallery.sort(sorting);
    fs::remove_all(folder, ignored);
}
}
