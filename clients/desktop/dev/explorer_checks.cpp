#include "dev/script.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <common/settings.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

int rowOf(const FolderTree & tree, const fs::path & folder)
{
    const auto row = std::ranges::find_if(tree.rows(), [&](const FolderRow & other) {
        return other.kind == FolderRow::Kind::Folder && other.path == folder;
    });
    return row == tree.rows().end() ? -1 : int(row - tree.rows().begin());
}

Rml::Element * elementOf(Script & script, const std::string & label)
{
    Rml::ElementList rows;
    script.find("#tree")->QuerySelectorAll(rows, ".folder");
    for (Rml::Element * row : rows)
        if (row->IsVisible() && row->GetAbsoluteTop() > 0.0f && row->QuerySelector(".label")->GetInnerRML() == label)
            return row;
    return nullptr;
}
}

void checkExplorer(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    Explorer & explorer = application.explorer();
    FolderTree & tree = explorer.tree();
    const fs::path root = *gallery.folder();
    const fs::path folder = root / "panel check";
    const fs::path settings_file = core::applicationDataFolder() / "settings of the checks.json";
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const auto source = std::ranges::find_if(gallery.photos(), [&](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    const auto photo_named = [&](const char * name) {
        const auto photo = std::ranges::find_if(gallery.photos(), [&](const GalleryPhoto & other) {
            return other.name == name && !other.is_gone;
        });
        return photo == gallery.photos().end() ? -1 : int(photo - gallery.photos().begin());
    };

    SDL_SetWindowSize(application.window(), 1100, 700);
    SDL_SyncWindow(application.window());
    script.waitUntil([&] { return rowOf(tree, root) >= 0; });
    script.settle();
    const bool was_included = explorer.settings().include_subfolders;
    script.click(script.middleOf(script.find(".switch")));
    script.settle();
    report.check("photos in subfolders are only shown after the switch in the panel", !was_included &&
        explorer.settings().include_subfolders);
    script.settle();
    const int shown = rowOf(tree, root);
    report.check("the tree shows the way to the folder", shown >= 0 && tree.rows()[size_t(shown)].is_shown &&
        elementOf(script, folderLabel(root)));

    if (!tree.rows()[size_t(shown)].is_open)
        tree.toggle(shown);
    fs::create_directories(folder / "inside");
    const auto is_closed = [&] {
        const int row = rowOf(tree, root);
        return row >= 0 && tree.rows()[size_t(row)].can_open && !tree.rows()[size_t(row)].is_open;
    };
    script.waitUntil([&] { return rowOf(tree, folder) >= 0 || is_closed(); });
    if (is_closed())
        tree.toggle(rowOf(tree, root));
    report.check("a new folder appears in the tree", script.waitUntil([&] { return rowOf(tree, folder) >= 0; }));
    script.settle();
    fs::copy_file(source, folder / "a.CR2");
    fs::copy_file(source, folder / "inside" / "b.CR2");
    report.check("new photos appear", script.waitUntil([&] { return photo_named("a.CR2") >= 0 && photo_named("b.CR2") >= 0; }));

    explorer.view().focus();
    tree.setCursor(rowOf(tree, folder));
    script.settle();
    script.key(SDLK_RIGHT);
    script.waitUntil([&] { return rowOf(tree, folder / "inside") >= 0; });
    script.key(SDLK_RIGHT);
    script.settle();
    report.check("the arrow keys open a folder and go into it", tree.cursor() == rowOf(tree, folder / "inside"));
    script.key(SDLK_LEFT);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return isSamePath(*gallery.folder(), folder); });
    script.settle();
    report.check("Enter shows the photos with those in subfolders", isSamePath(*gallery.folder(), folder) &&
        gallery.count() == 2, std::format("{} photos", gallery.count()));
    script.click(script.middleOf(script.find(".switch")));
    script.settle();
    script.settle();
    report.check("the switch leaves out subfolders", gallery.count() == 1, std::format("{} photos", gallery.count()));

    gallery.select(photo_named("a.CR2"));
    const uint64_t list = gallery.listNumber();
    const int photo = gallery.current();
    const int version = gallery.photos()[size_t(photo)].version;
    fs::rename(folder / "a.CR2", folder / "renamed.CR2");
    script.waitUntil([&] { return photo_named("renamed.CR2") >= 0; });
    script.settle();
    report.check("a renamed photo stays selected and keeps its thumbnail", gallery.listNumber() == list &&
        gallery.current() == photo && photo_named("renamed.CR2") == photo &&
        gallery.photos()[size_t(photo)].version == version && application.ui().gallery().missing(gallery) == 0);

    std::ifstream in(source, std::ios::binary);
    const std::string data{std::istreambuf_iterator<char>(in), {}};
    {
        std::ofstream out(folder / "slow.CR2", std::ios::binary);
        out.write(data.data(), 20'000);
        out.flush();
        script.waitUntil([&] { return photo_named("slow.CR2") >= 0; });
        script.runFor(1500);
        const int slow = photo_named("slow.CR2");
        report.check("a file that is still written is not called damaged", slow >= 0 &&
            !script.find(".card.unreadable"));
        out.write(data.data() + 20'000, std::streamsize(data.size()) - 20'000);
    }
    report.check("and gets its thumbnail at the end", script.waitUntil([&] {
        const int slow = photo_named("slow.CR2");
        return slow >= 0 && !gallery.photos()[size_t(slow)].is_failed && !gallery.photos()[size_t(slow)].is_arriving;
    }) && gallery.current() == photo);

    script.settle();
    script.runFor(1500);
    const uint64_t order = gallery.orderNumber();
    const int frames = application.framesDrawn();
    std::ofstream(folder / "renamed.CR2.note.json") << "{}";
    fs::remove(folder / "renamed.CR2.note.json");
    script.runFor(3000);
    report.check("small files next to the photos change nothing", gallery.orderNumber() == order &&
        application.framesDrawn() == frames, std::format("{} frames", application.framesDrawn() - frames));

    script.move(script.middleOf(elementOf(script, "panel check")));
    script.settle();
    script.click(script.middleOf(elementOf(script, "panel check")->QuerySelector(".star")));
    script.settle();
    report.check("the star makes a favourite", std::ranges::contains(tree.favourites(), folder));
    script.click(script.middleOf(script.find("#folders-edge")));
    const model::Point edge = script.middleOf(script.find("#folders-edge"));
    script.press(edge);
    script.move({edge.x + 40.0f, edge.y}, true);
    script.move({edge.x + 60.0f, edge.y}, true);
    script.release({edge.x + 60.0f, edge.y});
    script.settle();
    report.check("the edge changes the width", std::abs(explorer.settings().folders_width - 300.0f) < 6.0f,
        std::format("{}", explorer.settings().folders_width));

    core::DiskFileSystem disk;
    const auto allowed = common::changeSettings(disk, settings_file, [&](common::Settings & settings) {
        settings.mcp_folders = {root};
        return model::Result<void>();
    });
    script.waitUntil([&] { return !explorer.nextDeadline(); });
    script.runFor(300);
    const auto saved = common::readSettings(disk, settings_file);
    report.check("the settings are saved and keep what the command line has changed", allowed && saved &&
        saved->mcp_folders == std::vector{root} && saved->gallery == explorer.settings() &&
        saved->gallery.last_folder == folder && !saved->gallery.include_subfolders);

    const float grid = script.find("#gallery")->GetClientWidth();
    script.key(SDLK_B, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+B hides the panel", script.find("#gallery")->GetClientWidth() > grid + 200.0f &&
        !script.find("#tree")->IsVisible(true));
    script.key(SDLK_B, SDL_KMOD_LCTRL);
    script.settle();
    report.check("and shows it again", script.find("#gallery")->GetClientWidth() == grid && explorer.view().hasFocus());
    script.key(SDLK_ESCAPE);
    script.click(script.middleOf(script.find(".switch")));
    script.settle();

    application.open(root);
    script.waitUntil([&] { return isSamePath(*gallery.folder(), root); });
    script.settle();
    fs::remove_all(folder);
    report.check("removed folders and photos disappear", script.waitUntil([&] {
        return rowOf(tree, folder) < 0 && photo_named("renamed.CR2") < 0 && photo_named("b.CR2") < 0;
    }));
    script.click(script.middleOf(script.find(".switch")));
    script.settle();
    report.check("only visible rows have elements", explorer.view().elements() < 40,
        std::format("{} rows, {} elements", tree.rows().size(), explorer.view().elements()));
}
}
