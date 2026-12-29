#include "dev/script.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <core/file_system.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

int rowOf(const FolderTree & tree, const fs::path & folder)
{
    const auto row = std::ranges::find_if(tree.rows(), [&](const FolderRow & other) {
        return other.kind == FolderRow::Kind::Folder && isSamePath(other.path, folder);
    });
    return row == tree.rows().end() ? -1 : int(row - tree.rows().begin());
}

int photoAt(const Gallery & gallery, const fs::path & file)
{
    const auto photo = std::ranges::find_if(gallery.photos(), [&](const GalleryPhoto & other) {
        return other.stamp.path == file && !other.is_gone;
    });
    return photo == gallery.photos().end() ? -1 : int(photo - gallery.photos().begin());
}

std::string noticeOf(Application & application)
{
    const Message notice = application.editor().notice();
    return notice ? notice(application.texts()) : std::string();
}

/// The dialog or menu.
class Popup
{
public:
    Popup(Application & application, Script & script) : m_application(application), m_script(script) {}

    Rml::ElementList buttons() const
    {
        Rml::ElementList all;
        dialogs().document().QuerySelectorAll(all, dialogs().isMenu() ? "#menu button" : ".dialog-buttons button");
        return all;
    }
    void click(size_t button)
    {
        m_script.click(m_script.middleOf(buttons().at(button)));
        m_script.settle();
    }
    std::string text(const char * selector) const
    {
        Rml::Element * element = dialogs().document().QuerySelector(selector);
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    }
    bool isOpen() const { return dialogs().isOpen(); }
    bool hasFocus() const
    {
        return m_application.ui().context().GetFocusElement()->GetOwnerDocument() == &dialogs().document();
    }
private:
    Dialogs & dialogs() const { return m_application.dialogs(); }

    Application & m_application;
    Script & m_script;
};

void openFolder(Application & application, Script & script, const fs::path & folder)
{
    application.open(folder);
    script.waitUntil([&] { return application.gallery().folder() && isSamePath(*application.gallery().folder(), folder); });
    script.settle();
    script.waitUntil([&] { return rowOf(application.explorer().tree(), folder) >= 0; });
    script.settle();
}

void chooseRow(Application & application, Script & script, const fs::path & folder)
{
    FolderTree & tree = application.explorer().tree();
    application.explorer().view().focus();
    tree.setCursor(rowOf(tree, folder));
    script.key(SDLK_UP);
    script.key(SDLK_DOWN);
    script.settle();
}

void checkFolders(Application & application, Script & script, Report & report, const fs::path & folder)
{
    FolderTree & tree = application.explorer().tree();
    Popup popup(application, script);
    chooseRow(application, script, folder);
    script.click(script.middleOf(script.find("#new-folder")));
    script.settle();
    report.check("the button for a new folder opens a dialog with the keyboard in it", popup.isOpen() && popup.hasFocus());
    script.type("empty one");
    script.key(SDLK_RETURN);
    const fs::path made = folder / "empty one";
    report.check("Enter makes the folder and the tree goes there", script.waitUntil([&] {
        return !popup.isOpen() && fs::is_directory(made) && tree.cursor() >= 0 && tree.cursor() == rowOf(tree, made);
    }) && isSamePath(*application.gallery().folder(), folder));
    script.settle();

    chooseRow(application, script, folder);
    script.key(SDLK_N, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    script.settle();
    script.type("empty one");
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !popup.text(".dialog-problem").empty(); }, 3000.0);
    report.check("a name that exists is explained in the dialog", popup.isOpen() && !popup.text(".dialog-problem").empty(),
        popup.text(".dialog-problem"));
    for (int i = 0; i < 5; ++i)
    {
        script.key(SDLK_TAB);
        script.settle();
        if (!popup.hasFocus())
            break;
    }
    report.check("Tab stays in the dialog", popup.hasFocus());
    script.runFor(500);
    const int frames = application.framesDrawn();
    script.runFor(3000);
    report.check("an open dialog draws nothing", application.framesDrawn() - frames <= 1,
        std::format("{} frames", application.framesDrawn() - frames));
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Esc closes it", !popup.isOpen() && !popup.hasFocus());

    std::ofstream(made / "desktop.ini") << "x";
    chooseRow(application, script, made);
    script.rightClick(script.middleOf(application.explorer().view().elementOf(rowOf(tree, made))));
    script.settle();
    report.check("a right click opens the menu of the folder", application.dialogs().isMenu() && popup.buttons().size() == 5,
        std::format("{} items", popup.buttons().size()));
    script.key(SDLK_UP);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !noticeOf(application).empty(); }, 3000.0);
    report.check("a folder with a hidden file stays", fs::exists(made / "desktop.ini") && !popup.isOpen(),
        noticeOf(application));
    fs::remove(made / "desktop.ini");
    application.editor().dismissNotice();
    chooseRow(application, script, made);
    script.key(SDLK_DELETE);
    report.check("Delete removes the empty folder", script.waitUntil([&] {
        return !fs::exists(made) && rowOf(tree, made) < 0;
    }), noticeOf(application));

    tree.setCursor(rowOf(tree, folder));
    if (!tree.rows()[size_t(tree.cursor())].is_open)
        tree.toggle(tree.cursor());
    script.waitUntil([&] { return rowOf(tree, folder / "target") >= 0; });
    script.settle();
    script.click(script.middleOf(script.find("#collapse")));
    script.settle();
    report.check("collapsing leaves the way to the shown folder", rowOf(tree, folder) >= 0 &&
        rowOf(tree, folder / "target") < 0);

    fs::create_directory(folder / "shown and empty");
    openFolder(application, script, folder / "shown and empty");
    chooseRow(application, script, folder / "shown and empty");
    script.key(SDLK_DELETE);
    report.check("after the shown folder is deleted, the one around it is shown", script.waitUntil([&] {
        return !fs::exists(folder / "shown and empty") && isSamePath(*application.gallery().folder(), folder);
    }), noticeOf(application));
    script.settle();
    script.key(SDLK_ESCAPE);
    script.settle();
}

void checkPhotos(Application & application, Script & script, Report & report, const fs::path & folder)
{
    Gallery & gallery = application.gallery();
    Editor & editor = application.editor();
    Popup popup(application, script);
    const fs::path a = folder / "a.CR2", renamed = folder / "renamed.CR2", moved = folder / "target" / "renamed.CR2";
    const int photo = photoAt(gallery, a);
    const size_t count = gallery.count();
    const auto is_same = [&](const fs::path & file) {
        return photoAt(gallery, file) == photo && gallery.current() == photo && gallery.count() == count &&
            application.ui().gallery().missing(gallery) == 0;
    };
    gallery.select(gallery.shown().back());
    script.settle();
    script.rightClick(script.middleOf(application.ui().gallery().elementOf(photo)));
    script.settle();
    report.check("a right click on a photo selects it and opens its menu", application.dialogs().isMenu() &&
        gallery.current() == photo && popup.buttons().size() == 17);
    script.click({5.0f, float(application.graphics().screen().size().height) - 60.0f});
    script.settle();
    report.check("a click beside the menu closes it", !popup.isOpen() && application.isInGallery());

    script.key(SDLK_F2);
    script.settle();
    script.type("b");
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !popup.text(".dialog-problem").empty(); }, 3000.0);
    report.check("a taken name is refused", popup.isOpen() && fs::exists(a), popup.text(".dialog-problem"));
    rmlui_dynamic_cast<Rml::ElementFormControlInput *>(application.dialogs().document().GetElementById("answer"))->Select();
    script.type("renamed");
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !popup.isOpen() && photoAt(gallery, renamed) >= 0; });
    const int version = gallery.photos()[size_t(photo)].version;
    script.settle();
    const bool at_once = is_same(renamed);
    script.runFor(3000);
    script.settle();
    report.check("a renamed photo keeps its place and thumbnail, also after the watcher", fs::exists(renamed) && at_once &&
        is_same(renamed) && gallery.photos()[size_t(photo)].version == version);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return photoAt(gallery, a) >= 0; });
    script.settle();
    const bool is_back = is_same(a) && fs::exists(a) && !fs::exists(renamed);
    script.key(SDLK_Y, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return photoAt(gallery, renamed) >= 0; });
    script.settle();
    report.check("Ctrl+Z takes back the new name of one photo, also after a refused one, and Ctrl+Y repeats it", is_back &&
        is_same(renamed) && fs::exists(renamed), noticeOf(application));

    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    const uint64_t number = editor.photoNumber();
    application.files().move({{renamed}}, folder / "target");
    bool was_empty = false;
    script.waitUntil([&] {
        was_empty |= !script.find("#photo")->IsClassSet("ready") || script.find(".canvas .empty")->IsVisible(true);
        return editor.document() && editor.document()->photo().path == moved;
    });
    script.settle();
    report.check("a moved photo stays open without a flicker", fs::exists(moved) && !fs::exists(renamed) && !was_empty &&
        editor.photoNumber() == number && !application.isInGallery() && photoAt(gallery, moved) == photo,
        noticeOf(application));

    application.explorer().toggleSubfolders();
    script.settle();
    script.settle();
    application.open(folder / "b.CR2");
    script.waitUntil([&] { return editor.document() && editor.document()->photo().path == folder / "b.CR2"; });
    script.settle();
    application.files().move({{folder / "b.CR2"}}, folder / "target");
    script.waitUntil([&] {
        return editor.document() && editor.document()->photo().path == folder / "target" / "b.CR2" &&
            photoAt(gallery, folder / "b.CR2") < 0;
    });
    script.settle();
    const int next = gallery.current();
    report.check("a photo that leaves the gallery stays open and the next one is selected", editor.document() &&
        editor.document()->photo().path == folder / "target" / "b.CR2" && next >= 0 &&
        photoAt(gallery, folder / "b.CR2") < 0);
    script.key(SDLK_RIGHT);
    report.check("the arrow key opens that one", next >= 0 && script.waitUntil([&] {
        return editor.document() && editor.document()->photo().path == gallery.photos()[size_t(next)].stamp.path;
    }));
    script.settle();

    script.key(SDLK_DELETE);
    script.settle();
    const fs::path open = editor.document()->photo().path;
    report.check("Delete asks first", popup.isOpen() && fs::exists(open), popup.text(".dialog-title"));
    script.key(SDLK_RETURN);
    script.settle();
    script.runFor(300);
    report.check("and Enter means no", !popup.isOpen() && fs::exists(open) && editor.document());

    const uint64_t before = editor.photoNumber();
    application.editor().dismissNotice();
    application.workspace().submitMove({open}, std::nullopt, [open]() -> model::Result<core::MovedFiles> {
        std::error_code error;
        fs::remove(open, error);
        return core::MovedFiles();
    }, [](const auto &) {});
    script.waitUntil([&] { return editor.photoNumber() > before && editor.document(); });
    script.settle();
    report.check("after a removed photo the next one opens", editor.document() && editor.document()->photo().path != open &&
        !application.isInGallery() && editor.document()->photo().path ==
        gallery.photos()[size_t(gallery.current())].stamp.path);
    script.key(SDLK_G);
    script.settle();
    application.explorer().toggleSubfolders();
    script.settle();
    script.settle();
}

void checkOtherDrive(Application & application, Script & script, Report & report, const fs::path & folder)
{
    const fs::path elsewhere = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_other_drive_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    if (isSamePath(elsewhere.root_path(), folder.root_path()))
        return;
    std::error_code ignored;
    fs::create_directories(elsewhere);
    Popup popup(application, script);
    const fs::path photo = folder / "to another drive.CR2";
    fs::copy_file(folder / "d.CR2", photo);
    script.waitUntil([&] { return photoAt(application.gallery(), photo) >= 0; });
    script.settle();
    const auto size = fs::file_size(photo);
    application.editor().dismissNotice();
    application.files().move({{photo}}, elsewhere);
    std::string hint;
    script.waitUntil([&] {
        if (popup.isOpen() && hint.empty())
            hint = popup.text(".dialog-content p");
        return !noticeOf(application).empty();
    });
    script.settle();
    report.check("a photo moves to another drive, with a hint and progress", !fs::exists(photo) && !popup.isOpen() &&
        fs::file_size(elsewhere / photo.filename(), ignored) == size && !hint.empty() &&
        photoAt(application.gallery(), photo) < 0, hint + " / " + noticeOf(application));
    fs::remove_all(elsewhere, ignored);
    application.editor().dismissNotice();
}

void checkRecycleBin(Application & application, Script & script, Report & report, const fs::path & folder)
{
    Gallery & gallery = application.gallery();
    Popup popup(application, script);
    const fs::path broken = folder / "PixelLight test, can be deleted, damaged.CR2", small = folder / "PixelLight test, can be deleted.dng";
    std::ofstream(broken) << "test";
    fs::copy_file(folder.parent_path() / "tiny" / "small.dng", small);
    script.waitUntil([&] { return photoAt(gallery, small) >= 0 && photoAt(gallery, broken) >= 0; });
    script.settle();
    const auto recycle = [&](const fs::path & photo) {
        gallery.select(photoAt(gallery, photo));
        script.settle();
        script.key(SDLK_DELETE);
        script.settle();
        popup.click(0);
    };
    recycle(broken);
    report.check("a photo that cannot be read goes to the recycle bin too", script.waitUntil([&] {
        return !fs::exists(broken) && photoAt(gallery, broken) < 0;
    }), noticeOf(application));
    script.settle();
    application.editor().dismissNotice();
    const size_t count = gallery.count();
    recycle(small);
    const bool gone = script.waitUntil([&] { return !fs::exists(small) && photoAt(gallery, small) < 0; });
    script.runFor(1500);
    report.check("the button moves the photo to the recycle bin and another one is selected", gone &&
        gallery.count() == count - 1 && gallery.positionOf(gallery.current()) >= 0, noticeOf(application));
}

void checkJpegs(Application & application, Script & script, Report & report, const fs::path & folder)
{
    Popup popup(application, script);
    const PhotoSort sorting = application.gallery().sorting();
    application.gallery().sort({SortBy::Name, false});
    openFolder(application, script, folder);
    Rml::ElementList marks;
    script.find("#gallery")->QuerySelectorAll(marks, ".raw-jpeg");
    report.check("photos with a JPEG have a mark, and the others are counted",
        std::ranges::count_if(marks, [](Rml::Element * mark) { return mark->IsVisible(true); }) == 3 &&
        application.gallery().hiddenJpegs() == 0, script.find("#hidden-jpegs span")->GetInnerRML());
    script.click(script.middleOf(script.find("#tidy")));
    script.waitUntil([&] { return !popup.text(".dialog-row").empty(); });
    script.settle();
    report.check("tidying shows first what it would do", popup.buttons().size() == 2 && fs::exists(folder / "IMG_7405.JPG"),
        popup.text(".dialog-buttons button"));
    popup.click(0);
    report.check("then the sure JPEGs move and the doubtful one stays", script.waitUntil([&] {
        return !popup.isOpen() && fs::exists(folder / "JPEG" / "IMG_7405.JPG") && fs::exists(folder / "JPEG" / "IMG_7619.JPG") &&
            !noticeOf(application).empty();
    }) && fs::exists(folder / "IMG_7677.JPG") && !fs::exists(folder / "IMG_7405.JPG"), noticeOf(application));
    script.waitUntil([&] { return application.gallery().photos()[0].has_jpeg != application.gallery().photos()[2].has_jpeg; });
    report.check("and are not counted as JPEGs without a photo", application.gallery().hiddenJpegs() == 0);
    application.gallery().sort(sorting);
}
}

void checkFiles(Application & application, Script & script, Report & report)
{
    const fs::path root = *application.gallery().folder();
    const fs::path folder = root / "file check";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path source = std::ranges::find_if(application.gallery().photos(), [&](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    fs::create_directories(folder / "target");
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    SDL_SetWindowSize(application.window(), 900, 700);
    SDL_SyncWindow(application.window());
    application.explorer().toggleSubfolders();
    openFolder(application, script, folder);
    checkFolders(application, script, report, folder);
    checkPhotos(application, script, report, folder);
    checkOtherDrive(application, script, report, folder);
    if (fs::exists(root / "tiny" / "small.dng"))
        checkRecycleBin(application, script, report, folder);
    if (fs::exists(root / "pairs"))
        checkJpegs(application, script, report, root / "pairs");
    application.editor().dismissNotice();
    application.explorer().toggleSubfolders();
    openFolder(application, script, root);
    fs::remove_all(folder);
}

void showFileDialogs(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    FolderTree & tree = application.explorer().tree();
    Gallery & gallery = application.gallery();
    const auto close = [&] {
        script.key(SDLK_ESCAPE);
        script.settle();
    };
    script.settle();
    script.waitUntil([&] { return rowOf(tree, *gallery.folder()) >= 0; });
    script.settle();
    chooseRow(application, script, *gallery.folder());
    const int row = rowOf(tree, *gallery.folder());
    script.rightClick(script.middleOf(application.explorer().view().elementOf(row)));
    script.settle();
    script.key(SDLK_DOWN);
    save("menu_folder_" + name);
    close();
    script.key(SDLK_N, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    script.settle();
    script.key(SDLK_RETURN);
    script.runFor(500);
    save("new_folder_" + name);
    close();
    script.key(SDLK_ESCAPE);
    script.goToFirstPhoto();
    script.settle();
    script.rightClick(script.middleOf(application.ui().gallery().elementOf(gallery.current())));
    script.settle();
    save("menu_photo_" + name);
    close();
    script.key(SDLK_F2);
    save("rename_" + name);
    close();
    script.key(SDLK_DELETE);
    save("recycle_" + name);
    close();
    if (!gallery.hasPairedJpegs())
        return;
    application.files().tidyJpegs();
    script.waitUntil([&] { return application.dialogs().document().QuerySelector(".dialog-row"); });
    save("tidy_" + name);
    close();
}
}
