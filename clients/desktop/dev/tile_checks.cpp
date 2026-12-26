#include "dev/script.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <ranges>
#include <core/file_system.h>
#include "dev/report.h"
#include "logic/folder_tree.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr int MANY_FOLDERS = 2000;

class Tiles
{
public:
    Tiles(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    GalleryView & view() const { return m_application.ui().gallery(); }
    void open(const fs::path & folder) const
    {
        m_application.open(folder);
        waitFor(folder);
    }
    bool waitFor(const fs::path & folder) const
    {
        const bool is_open = m_script.waitUntil([&] { return isSamePath(*gallery().folder(), folder) && !gallery().isListing(); });
        m_script.settle();
        return is_open;
    }
    void press(SDL_Keycode key) const
    {
        m_script.key(key);
        m_script.settle();
    }
    void click(const char * selector) const
    {
        m_script.click(m_script.middleOf(m_script.find(selector)));
        m_script.settle();
    }
    std::string names() const
    {
        std::string text;
        for (const FolderTile & tile : gallery().tiles())
            text += (text.empty() ? "" : ", ") + tile.name;
        return text;
    }
    int tileOf(const char * name) const
    {
        const auto tile = std::ranges::find(gallery().tiles(), name, &FolderTile::name);
        return tile == gallery().tiles().end() ? -1 : int(tile - gallery().tiles().begin());
    }
    std::string reading() const
    {
        Rml::Element * line = m_script.find("#reading");
        return line->IsVisible(true) ? m_script.find("#reading span")->GetInnerRML() : std::string();
    }
    std::string from() const
    {
        std::vector<std::string> folders;
        for (const int photo : gallery().shown())
            if (Rml::Element * cell = view().elementOf(photo))
                if (Rml::Element * line = cell->QuerySelector(".from"); line->IsVisible(true))
                    folders.push_back(line->GetInnerRML());
        std::ranges::sort(folders);
        std::string text;
        for (const std::string & folder : folders)
            text += (text.empty() ? "" : ", ") + folder;
        return text;
    }
private:
    Application & m_application;
    Script & m_script;
};

void hide(const fs::path & folder)
{
#ifdef _WIN32
    SetFileAttributesW(folder.c_str(), FILE_ATTRIBUTE_HIDDEN);
#else
    fs::rename(folder, folder.parent_path() / ("." + folder.filename().string()));
#endif
}

void checkKeyboard(Script & script, Report & report, const Tiles & window, const fs::path & folder)
{
    Gallery & gallery = window.gallery();
    window.press(SDLK_BACKSPACE);
    window.waitFor(folder);
    const int year = window.tileOf("2026");
    report.check("Backspace opens the folder around, with the cursor on the folder that was open",
        isSamePath(*gallery.folder(), folder) && gallery.currentTile() == year && year >= 0);
    report.check("the subfolders are tiles, without hidden ones and a tidied JPEG folder", window.names() ==
        "2026, empty one, never seen" && gallery.count() == 2, std::format("{}; {} photos", window.names(), gallery.count()));
    const auto is_plain = [&](const char * name) {
        return window.view().elementOfTile(window.tileOf(name))->QuerySelector(".plain")->IsVisible(true);
    };
    report.check("a folder that was opened has pictures, another one an icon", script.waitUntil([&] { return !is_plain("2026"); }) &&
        is_plain("never seen"));

    window.press(SDLK_HOME);
    const bool starts_at_tile = gallery.currentTile() == 0 && gallery.current() < 0 && gallery.selectedCount() == 0;
    window.press(SDLK_5);
    window.press(SDLK_DOWN);
    const bool is_at_photo = gallery.currentTile() < 0 && gallery.positionOf(gallery.current()) == 0;
    const bool is_unrated = std::ranges::none_of(gallery.photos(), [](const GalleryPhoto & photo) { return photo.mark.rating > 0; });
    window.press(SDLK_UP);
    report.check("the arrow keys go from the tiles to the photos and back", starts_at_tile && is_at_photo && gallery.currentTile() == 0);
    report.check("a key for photos does nothing on a tile", is_unrated);
    window.press(SDLK_RETURN);
    window.waitFor(folder / "2026");
    report.check("Enter opens the folder", isSamePath(*gallery.folder(), folder / "2026"));
    window.press(SDLK_RIGHT);
    window.press(SDLK_RETURN);
    window.waitFor(folder / "2026" / "inside");
    window.press(SDLK_BACKSPACE);
    window.waitFor(folder / "2026");
    window.press(SDLK_BACKSPACE);
    window.waitFor(folder);
    report.check("and Backspace goes back all the way", isSamePath(*gallery.folder(), folder));
}

void checkFilters(Application & application, Script & script, Report & report, const Tiles & window)
{
    Gallery & gallery = window.gallery();
    core::PhotoFilter filter;
    filter.min_rating = 5;
    gallery.filter(filter);
    script.settle();
    Rml::ElementList texts;
    application.ui().document().QuerySelectorAll(texts, ".photos > .empty");
    report.check("a filter leaves the tiles", gallery.shown().empty() && gallery.tiles().size() == 3 && window.view().elementOfTile(0) &&
        std::ranges::none_of(texts, [](Rml::Element * text) { return text->IsVisible(true); }));
    gallery.filter({});
    script.key(SDLK_F, SDL_KMOD_LCTRL);
    script.settle();
    script.type("a");
    script.settle();
    report.check("a search hides them", gallery.tiles().empty() && !window.view().elementOfTile(0) && gallery.shown().size() == 1);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_ESCAPE);
    report.check("and brings them back", gallery.tiles().size() == 3, std::format("\"{}\"", gallery.searchText()));
    script.key(SDLK_ESCAPE);
    application.explorer().view().focus();
    script.key(SDLK_ESCAPE);
    script.settle();
}

void checkInside(Application & application, Script & script, Report & report, const Tiles & window, const fs::path & folder)
{
    Gallery & gallery = window.gallery();
    window.click("#show-inside");
    window.waitFor(folder);
    report.check("the switch above the photos shows all photos inside, with their folders", gallery.count() == 5 &&
        gallery.tiles().empty() && window.from().contains("inside") && !application.explorer().settings().include_subfolders,
        std::format("{} photos from {}", gallery.count(), window.from()));
    window.click("#show-inside");
    window.waitFor(folder);
    report.check("and leads back", gallery.count() == 2 && gallery.tiles().size() == 3 && window.from().empty());
    window.click("#show-inside");
    window.waitFor(folder);
    window.open(folder / "2026");
    report.check("another folder starts without it", gallery.count() == 1 && gallery.tiles().size() == 1);
    window.open(folder);

    window.click("#show-all");
    script.waitUntil([&] { return gallery.showsAll() && !gallery.isListing(); });
    script.settle();
    report.check("all photos have no tiles but their folders", gallery.tiles().empty() && !window.from().empty(), window.from());
    window.click("#filters .choices button");
    window.waitFor(folder);
}

void checkStop(Script & script, Report & report, const Tiles & window, const fs::path & folder)
{
    Gallery & gallery = window.gallery();
    const fs::path many = folder / "many";
    for (int i = 0; i < MANY_FOLDERS; ++i)
        fs::create_directories(many / std::format("{:04}", i));
    window.open(many);
    const auto elements = std::ranges::count_if(std::views::iota(0, int(gallery.tiles().size())), [&](int tile) {
        return window.view().elementOfTile(tile) != nullptr;
    });
    report.check("only visible tiles have elements", gallery.tiles().size() == size_t(MANY_FOLDERS) && elements > 0 && elements < 100,
        std::format("{} elements", elements));
    script.click(script.middleOf(script.find("#show-inside")));
    const bool has_line = script.waitUntil([&] { return !window.reading().empty(); });
    const std::string line = window.reading();
    const auto start = std::chrono::steady_clock::now();
    script.click(script.middleOf(script.find("#reading button")));
    script.waitUntil([&] { return !gallery.isListing(); });
    const double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    script.settle();
    const size_t read = gallery.readFolderCount();
    script.runFor(500);
    report.check("reading can be stopped, and the line says so", has_line && gallery.isStopped() && read < size_t(MANY_FOLDERS) &&
        gallery.readFolderCount() == read && time < 500.0 && !window.reading().empty() && window.reading() != line,
        std::format("{} / {}, {:.0f} ms", line, window.reading(), time));
    window.click("#reading button:nth-of-type(2)");
    script.waitUntil([&] { return !gallery.isListing(); }, 60000.0);
    script.settle();
    report.check("and started again", !gallery.isStopped() && gallery.readFolderCount() == size_t(MANY_FOLDERS) + 1 &&
        window.reading().empty(), std::format("{} folders", gallery.readFolderCount()));
}

void checkDrive(Application & application, Script & script, Report & report, const Tiles & window, const fs::path & folder)
{
    Gallery & gallery = window.gallery();
    application.explorer().toggleSubfolders();
    window.waitFor(folder);
    const fs::path drive = driveOf(folder);
    const auto start = std::chrono::steady_clock::now();
    application.open(drive);
    script.waitUntil([&] { return isSamePath(*gallery.folder(), drive) && !gallery.tiles().empty(); });
    const double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    window.waitFor(drive);
    report.check("a whole drive shows only tiles, and the switch for subfolders is not active", gallery.readFolderCount() == 1 &&
        !gallery.tiles().empty() && script.find("#folders .subfolders")->IsClassSet("off"),
        std::format("{} tiles after {:.0f} ms", gallery.tiles().size(), time));
    window.open(folder);
    const bool has_setting = gallery.count() == 5 && !script.find("#folders .subfolders")->IsClassSet("off");
    application.explorer().toggleSubfolders();
    window.waitFor(folder);
    report.check("the setting still counts for other folders", has_setting && gallery.count() == 2);
}
}

void checkTiles(Application & application, Script & script, Report & report)
{
    const Tiles window(application, script);
    Gallery & gallery = window.gallery();
    const fs::path root = *gallery.folder();
    const fs::path folder = root / "tile check";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path source = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    for (const char * name : {"2026/inside", "empty one", "never seen", "hidden", "JPEG"})
        fs::create_directories(folder / name);
    hide(folder / "hidden");
    for (const char * name : {"a.CR2", "b.CR2", "2026/c.CR2", "2026/inside/d.CR2", "never seen/e.CR2"})
        fs::copy_file(source, folder / name);
    std::ofstream(folder / "JPEG" / "a.JPG") << "x";
    SDL_SetWindowSize(application.window(), 1100, 700);
    SDL_SyncWindow(application.window());

    window.open(folder / "2026");
    script.waitUntil([&] { return window.view().missing(gallery) == 0; });
    checkKeyboard(script, report, window, folder);
    script.doubleClick(script.middleOf(window.view().elementOfTile(window.tileOf("2026"))));
    window.waitFor(folder / "2026");
    report.check("a double-click opens a folder", isSamePath(*gallery.folder(), folder / "2026"));
    window.open(folder);
    fs::create_directories(folder / "brand new");
    const bool appears = script.waitUntil([&] { return window.tileOf("brand new") >= 0; });
    fs::remove(folder / "brand new");
    report.check("tiles follow the disk", appears && script.waitUntil([&] { return window.tileOf("brand new") < 0; }));
    script.settle();
    checkFilters(application, script, report, window);
    checkInside(application, script, report, window, folder);
    checkDrive(application, script, report, window, folder);
    checkStop(script, report, window, folder);
    window.open(root);
    fs::remove_all(folder, ignored);
}
}
