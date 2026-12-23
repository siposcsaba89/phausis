#include "dev/script.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <rawio/jpeg_files.h>

namespace desktop::dev
{
namespace
{
using Save = std::function<void(const std::string &)>;

void showGallery(Application & application, Script & script, const std::string & name, const Save & save)
{
    if (application.gallery().shown().empty())
        return save("no_photos_" + name);
    script.key(SDLK_HOME);
    script.key(SDLK_RIGHT);
    script.move(script.middleOf(script.find(".cells .card:nth-child(4)")));
    save("gallery_" + name);
    Explorer & explorer = application.explorer();
    if (application.gallery().shown().size() > 3 && !explorer.tree().rows().empty())
    {
        FolderTree & tree = explorer.tree();
        const std::filesystem::path folder = *application.gallery().folder();
        const auto shown = std::ranges::find_if(tree.rows(), [](const FolderRow & row) {
            return row.kind == FolderRow::Kind::Folder && row.is_shown;
        });
        const int row = int(shown - tree.rows().begin());
        if (shown != tree.rows().end() && !shown->is_open)
            tree.toggle(row);
        script.settle();
        script.runFor(300);
        script.settle();
        explorer.view().focus();
        tree.setCursor(row);
        for (int i = 0; i < 3; ++i)
            script.key(SDLK_DOWN);
        script.settle();
        script.move(script.middleOf(script.find(".folder.cursor .label")));
        script.runFor(900);
        save("tree_" + name);
        tree.setFavourites({folder, folder / "2025", folder / "gone"});
        script.settle();
        std::filesystem::create_directory(folder / "gone");
        std::filesystem::remove(folder / "gone");
        script.waitUntil([&] { return tree.rows()[3].is_unreadable; });
        script.key(SDLK_HOME);
        script.settle();
        script.key(SDLK_DOWN);
        script.key(SDLK_DOWN);
        script.settle();
        script.move(script.middleOf(script.find(".folder.cursor .label")));
        script.runFor(900);
        save("favourites_" + name);
        script.key(SDLK_ESCAPE);
        tree.setFavourites({});
    }
    for (const auto & [text, picture] : {std::pair(u8"\u0151sz", "search_"), {u8"ny\u00E1r", "nothing_found_"}})
    {
        script.key(SDLK_F, SDL_KMOD_LCTRL);
        script.settle();
        script.type(reinterpret_cast<const char *>(text));
        save(picture + name);
        script.key(SDLK_ESCAPE);
        script.settle();
    }
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    save("opened_" + name);
    script.key(SDLK_G);
    script.settle();
}
}

int runScreenshots(Application & application, Script & script, const std::filesystem::path & folder)
{
    std::filesystem::create_directories(folder);
    const auto save = [&](const std::string & name) {
        script.settle();
        const model::Image rgba = application.graphics().screen().readImage();
        model::Image rgb{rgba.size, model::OutputFormat::Rgb8, {}};
        for (size_t i = 0; i < rgba.pixels.size(); i += 4)
            rgb.pixels.insert(rgb.pixels.end(), {rgba.pixels[i], rgba.pixels[i + 1], rgba.pixels[i + 2]});
        const auto written = rawio::JpegFiles().writeJpeg(rgb, folder / (name + ".jpg"), {.quality = 97},
            model::ExistingFile::Replace);
        if (!written)
            std::fprintf(stderr, "%s\n", written.error().message.c_str());
    };
    const std::optional<std::filesystem::path> photo = application.editor().document() ?
        std::optional(application.editor().document()->photo().path) : std::nullopt;
    for (const auto & [name, size, scale] : {std::tuple("100", model::Size{1600, 900}, 1.0f),
                                             std::tuple("200", model::Size{3200, 1800}, 2.0f)})
    {
        application.drawToImage(size, scale);
        if (application.isInGallery() && application.gallery().folder())
        {
            showGallery(application, script, name, save);
            continue;
        }
        save(std::string(photo ? "photo_" : "empty_") + name);
        if (!photo)
            continue;
        script.press(script.onThumb("exposure"));
        script.move(script.onRail("exposure", 0.54f), true);
        script.runFor(300);
        script.waitUntil([&] { return application.shownPicture() == application.requestedPicture(); });
        const model::Image drag = application.graphics().screen().readImage();
        script.release(script.onRail("exposure", 0.54f));
        script.settle();
        script.move(script.middleOf(script.find(".tools .bare:nth-child(2)")));
        script.runFor(900);
        application.editor().showNotice(
            "The edits of IMG_0001.CR2 could not be saved. PixelLight tries again by itself.");
        save(std::string("edited_") + name);
        application.editor().dismissNotice();
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.click(script.middleOf(script.find(".zoombar .full")));
        script.settle();
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.runFor(300);
        save(std::string("zoomed_") + name);
        script.key(SDLK_ESCAPE);
        script.key(SDLK_0, SDL_KMOD_LCTRL);
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
    }
    if (application.gallery().folder() && application.isInGallery())
    {
        application.drawToImage(model::Size{820, 640});
        save("gallery_small");
        script.key(SDLK_B, SDL_KMOD_LCTRL);
        save("gallery_small_no_panel");
        script.key(SDLK_B, SDL_KMOD_LCTRL);
        script.settle();
    }
    return 0;
}
}
