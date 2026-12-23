#include "dev/script.h"

#include <cstdio>
#include <rawio/jpeg_files.h>

namespace desktop::dev
{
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
        script.move(script.middleOf(script.find(".tools button:nth-child(2)")));
        script.runFor(900);
        application.editor().showNotice(
            "The edits of IMG_0001.CR2 could not be saved. PixelLight tries again by itself.");
        save(std::string("edited_") + name);
        application.editor().dismissNotice();
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.click(script.middleOf(script.find(".zoombar button:nth-child(2)")));
        script.settle();
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.runFor(300);
        save(std::string("zoomed_") + name);
        script.key(SDLK_ESCAPE);
        script.key(SDLK_0, SDL_KMOD_LCTRL);
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
    }
    return 0;
}
}
