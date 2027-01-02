#include "dev/script.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <core/commands.h>
#include <dev/picture_files.h>

namespace desktop::dev
{
namespace
{
constexpr float SCALE = 1.25f;
constexpr model::Size WINDOW{1600, 1000};
constexpr model::Size TALL_WINDOW{1600, 1720};

struct Pictures
{
    Application & application;
    Script & script;
    std::filesystem::path folder;

    /// The whole window, or only one part of it.
    void save(const std::string & name, Rml::Element * part = nullptr) const
    {
        script.settle();
        const model::Image window = application.graphics().screen().readImage();
        int left = 0, top = 0, right = window.size.width, bottom = window.size.height;
        if (part)
        {
            const Rml::Vector2f start = part->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f size = part->GetBox().GetSize(Rml::BoxArea::Border);
            left = std::clamp(int(start.x), 0, right);
            top = std::clamp(int(start.y), 0, bottom);
            right = std::clamp(int(start.x + size.x), left, right);
            bottom = std::clamp(int(start.y + size.y), top, bottom);
        }
        model::Image picture{{right - left, bottom - top}, model::OutputFormat::Rgb8, {}};
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
            {
                const auto pixel = window.pixels.begin() + (ptrdiff_t(y) * window.size.width + x) * 4;
                picture.pixels.insert(picture.pixels.end(), pixel, pixel + 3);
            }
        if (const auto written = pictureFiles().writeJpeg(picture, folder / (name + ".jpg"), {.quality = 86},
                model::ExistingFile::Replace); !written)
            std::fprintf(stderr, "%s\n", written.error().message.c_str());
    }

    void select(const std::string & name) const
    {
        Gallery & gallery = application.gallery();
        const auto photo = std::ranges::find(gallery.photos(), name, &GalleryPhoto::name);
        if (photo == gallery.photos().end())
        {
            std::fprintf(stderr, "%s is missing\n", name.c_str());
            return;
        }
        gallery.select(int(photo - gallery.photos().begin()));
        script.settle();
    }

    void open(const std::string & name) const
    {
        if (!application.isInGallery())
            script.key(SDLK_G);
        select(name);
        script.key(SDLK_RETURN);
        script.waitUntil([&] { return !application.isInGallery(); });
        script.settle();
    }

    void set(const std::vector<std::pair<model::ParamId, float>> & settings) const
    {
        for (const auto & [id, value] : settings)
            application.editor().set(id, value);
        script.rest();
    }
};
}

static void takeTouchPictures(Application & application, Script & script, const Pictures & pictures)
{
    using Id = model::ParamId;
    constexpr float TABLET = 1.5f;
    Gallery & gallery = application.gallery();
    application.drawToImage(model::Size{1746, 1166}, TABLET);
    script.waitUntil([&] { return gallery.folder().has_value(); });
    application.explorer().toggleSubfolders();
    script.waitUntil([&] { return gallery.count() > 0; });
    pictures.save("tablet_gallery");
    pictures.open("DSC_1561.NEF");
    pictures.set({{Id::exposure, 0.3f}, {Id::highlights, -45.0f}, {Id::shadows, 40.0f}, {Id::vibrance, 15.0f}});
    pictures.save("tablet_editor");
    script.key(SDLK_G);
    pictures.select("DSC_1561.NEF");
    application.drawToImage(model::Size{1166, 1746}, TABLET);
    script.key(SDLK_SPACE);
    pictures.save("tablet_large");
}

int takeManualPictures(Application & application, Script & script, const std::filesystem::path & folder)
{
    using Id = model::ParamId;
    if (application.shared().settings.now().layout == "touch")
    {
        takeTouchPictures(application, script, {application, script, folder});
        return 0;
    }
    const Pictures pictures{application, script, folder};
    Gallery & gallery = application.gallery();
    FolderTree & tree = application.explorer().tree();
    std::filesystem::create_directories(folder);
    application.drawToImage(WINDOW, SCALE);
    script.waitUntil([&] { return gallery.folder() && !tree.rows().empty(); });
    application.explorer().toggleSubfolders();
    script.waitUntil([&] { return gallery.count() > 0; });
    script.settle();
    const std::filesystem::path photos = *gallery.folder();
    tree.setPlaces({{photos, core::toUtf8(photos.filename())}});
    script.settle();

    for (const auto & [name, stars, flag] : {std::tuple("DSC_1561.NEF", SDLK_5, SDLK_P), {"IMG_5635.CR3", SDLK_4, SDLK_P},
             {"DSC_8079.NEF", SDLK_4, SDLK_U}, {"IMG_7897.CR3", SDLK_3, SDLK_U}, {"DSC_1883.NEF", SDLK_5, SDLK_P},
             {"IMG_4662.CR3", SDLK_2, SDLK_U}, {"DSC_1325.NEF", SDLK_0, SDLK_X}, {"IMG_4694.CR3", SDLK_3, SDLK_U}})
    {
        pictures.select(name);
        script.key(stars);
        script.key(flag);
        script.settle();
    }
    pictures.open("DSC_8079.NEF");
    pictures.set({{Id::exposure, -0.35f}, {Id::contrast, 30.0f}, {Id::blacks, -35.0f}, {Id::vibrance, 25.0f}});
    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.settle();
    script.move({});
    pictures.save("compare");
    script.key(SDLK_ESCAPE);
    pictures.open("DSC_1561.NEF");
    pictures.set({{Id::exposure, 0.3f}, {Id::highlights, -45.0f}, {Id::shadows, 40.0f}, {Id::vibrance, 15.0f}});
    pictures.save("editor");
    script.key(SDLK_L);
    script.settle();
    script.click(script.middleOf(script.find(".shapes button")));
    script.settle();
    script.drag(script.onPhoto(0.5f, 0.06f), script.onPhoto(0.5f, 0.4f));
    script.drag(script.onThumb("local.exposure"), script.onRail("local.exposure", 0.35f));
    script.move({});
    pictures.save("gradients");
    script.key(SDLK_DELETE);
    script.settle();
    script.key(SDLK_L);
    application.drawToImage(TALL_WINDOW, SCALE);
    script.settle();
    script.click(script.middleOf(script.find(".section[section=\"curve\"] .fold")));
    script.settle();
    script.click(script.onCurve(0.72f, 0.78f));
    script.click(script.onCurve(0.25f, 0.19f));
    script.settle();
    pictures.save("panel", script.find(".panel"));
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.click(script.middleOf(script.find(".section[section=\"curve\"] .fold")));
    application.drawToImage(WINDOW, SCALE);

    pictures.open("DSC_2218.NEF");
    script.key(SDLK_C);
    script.settle();
    script.enter("angle", "-1.5");
    script.key(SDLK_RETURN);
    script.settle();
    script.press(script.onCrop(0.0f, 0.0f));
    script.move(script.onCrop(0.2f, 0.2f), true);
    script.runFor(300);
    script.release(script.onCrop(0.0f, 0.0f));
    script.settle();
    pictures.save("crop");
    script.key(SDLK_ESCAPE);

    pictures.open("DSC_1561.NEF");
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    pictures.save("export", application.dialogs().document().QuerySelector("#dialog"));
    script.key(SDLK_ESCAPE);
    script.key(SDLK_G);
    gallery.sort({core::SortBy::Name, false});
    script.settle();
    script.goToFirstPhoto();
    pictures.select("DSC_1561.NEF");
    script.move({});
    pictures.save("gallery");
    pictures.select("DSC_1883.NEF");
    script.key(SDLK_SPACE);
    script.settle();
    pictures.save("large");
    script.key(SDLK_ESCAPE);
    pictures.select("IMG_5635.CR3");
    script.key(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    script.key(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    script.settle();
    pictures.save("selection", script.find(".footer"));
    showImport(application, script, "manual", [&](const std::string & name) {
        script.settle();
        if (name == "import_photos_manual")
            pictures.save("import", application.dialogs().document().QuerySelector("#dialog"));
    });
    return 0;
}

int takePagePictures(Application & application, Script & script, const std::filesystem::path & folder)
{
    using Id = model::ParamId;
    const Pictures pictures{application, script, folder};
    Gallery & gallery = application.gallery();
    FolderTree & tree = application.explorer().tree();
    std::filesystem::create_directories(folder);
    application.drawToImage(WINDOW, SCALE);
    script.waitUntil([&] { return gallery.folder() && gallery.count() > 0 && !tree.rows().empty(); });
    const std::filesystem::path photos = *gallery.folder();
    tree.setPlaces({{photos, core::toUtf8(photos.filename())}});
    script.settle();
    for (const auto & [name, stars] : {std::pair("IMG_6909.CR2", SDLK_5), {"IMG_0434.CR2", SDLK_4}, {"IMG_6019.CR2", SDLK_4},
             {"IMG_6453.CR2", SDLK_3}, {"IMG_0215.CR2", SDLK_5}, {"IMG_8383.CR2", SDLK_3}})
    {
        pictures.select(name);
        script.key(stars);
        script.settle();
    }
    pictures.open("IMG_8383.CR2");
    pictures.set({{Id::contrast, 30.0f}, {Id::highlights, -35.0f}, {Id::blacks, -35.0f}, {Id::vibrance, 35.0f}});
    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.settle();
    script.move({});
    pictures.save("compare");
    script.key(SDLK_ESCAPE);
    pictures.open("IMG_6909.CR2");
    pictures.set({{Id::exposure, -0.6f}, {Id::contrast, 15.0f}, {Id::highlights, -60.0f}, {Id::shadows, 50.0f}, {Id::blacks, -15.0f}, {Id::vibrance, 10.0f}});
    pictures.save("editor");
    script.key(SDLK_G);
    if (application.explorer().isInfoShown())
        application.explorer().toggleInfo();
    gallery.sort({core::SortBy::Name, false});
    script.settle();
    script.goToFirstPhoto();
    pictures.select("IMG_6909.CR2");
    script.move({});
    pictures.save("gallery");
    return 0;
}
}
