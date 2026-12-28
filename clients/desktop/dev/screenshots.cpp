#include "dev/script.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <functional>
#include <core/commands.h>
#include <core/presets.h>
#include <rawio/jpeg_files.h>
#include "logic/messages.h"

namespace desktop::dev
{
namespace
{
using Save = std::function<void(const std::string &)>;

void showGallery(Application & application, Script & script, const std::string & name, const Save & save)
{
    if (application.gallery().shown().empty())
        return save("no_photos_" + name);
    script.goToFirstPhoto();
    for (const SDL_Keycode key : {SDLK_4, SDLK_P, SDLK_RIGHT, SDLK_X, SDLK_RIGHT, SDLK_2, SDLK_LEFT})
    {
        script.key(key);
        script.settle();
    }
    script.move(script.middleOf(script.find(".cells .card:nth-child(4)")));
    save("gallery_" + name);
    script.key(SDLK_I);
    script.key(SDLK_RIGHT);
    script.key(SDLK_DOWN);
    script.settle();
    save("info_" + name);
    script.key(SDLK_I);
    script.settle();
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
        script.goToFirstPhoto();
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
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    save("export_" + name);
    for (const char * selector : {".setting[field=\"2\"] .opener", "#menu > div:nth-child(2) button"})
    {
        script.click(script.middleOf(application.dialogs().document().QuerySelector(selector)));
        script.settle();
    }
    save("export_tiff_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    script.key(SDLK_G);
    script.settle();
}

void showFilters(Application & application, Script & script, const std::string & name, const Save & save)
{
    const auto open = [&](const char * selector) {
        script.click(script.middleOf(script.find(selector)));
        script.settle();
    };
    const auto choose = [&](int item) {
        script.click(script.middleOf(application.dialogs().document().QuerySelector(
            "#menu div:nth-child(" + std::to_string(item) + ") button")));
        script.settle();
    };
    open("#screen-button");
    save("screen_colours_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    open("#manual-button");
    save("help_menu_" + name);
    choose(2);
    save("problem_report_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    open("#sort-list");
    save("sorting_" + name);
    choose(4);
    save("sharpness_" + name);
    script.click(script.middleOf(script.find(".help-button[topic=\"sharpness\"]")));
    script.runFor(300);
    save("help_sharpness_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    open("#sort-list");
    choose(1);
    open("#filter-more");
    save("filter_more_" + name);
    choose(2);
    save("filter_cameras_" + name);
    choose(2);
    save("filtered_" + name);
    script.click(script.middleOf(script.find("#clear-filter")));
    script.settle();
}

void showPhotoTools(Script & script, const std::string & name, const Save & save)
{
    script.key(SDLK_J);
    script.move(script.middleOf(script.find(".clipping button")));
    script.runFor(900);
    save("clipped_" + name);
    script.key(SDLK_J);
    script.click(script.middleOf(script.find(".control[param=\"profile\"] .opener")));
    script.settle();
    script.key(SDLK_DOWN);
    save("profiles_" + name);
    script.key(SDLK_ESCAPE);
    script.click(script.onCurve(0.75f, 0.75f));
    script.press(script.onCurve(0.25f, 0.25f));
    script.move(script.onCurve(0.27f, 0.14f), true);
    script.runFor(500);
    save("curve_drag_" + name);
    script.release(script.onCurve(0.27f, 0.14f));
    for (const char * choice : {"off", "before_after"})
    {
        const model::Point button = script.middleOf(script.find(std::string(".background button:nth-child(") +
            (choice[0] == 'o' ? "3)" : "2)")));
        script.click(button);
        script.move(script.onCurve(0.5f, 0.5f));
        script.move(button);
        script.runFor(900);
        save("curve_" + std::string(choice) + "_" + name);
    }
    for (const char * topic : {"histogram", "curve"})
    {
        script.click(script.middleOf(script.find(".help-button[topic=\"" + std::string(topic) + "\"]")));
        script.runFor(300);
        save("help_" + std::string(topic) + "_" + name);
    }
    script.key(SDLK_ESCAPE);
    script.settle();
    for (const char * section : {"light", "curve"})
        script.click(script.middleOf(script.find(".section[section=\"" + std::string(section) + "\"] .fold")));
    script.settle();
    save("folded_" + name);
    for (const char * section : {"light", "curve"})
        script.click(script.middleOf(script.find(".section[section=\"" + std::string(section) + "\"] .fold")));
    script.settle();
    script.move(script.middleOf(script.find(".zoombar .step:not(.off)")));
    script.runFor(900);
    save("label_" + name);
    script.key(SDLK_W);
    script.move(script.middleOf(script.find("#photo")));
    save("picker_" + name);
    script.move(script.middleOf(script.find(".white-balance .pick")));
    script.runFor(900);
    save("picker_label_" + name);
    script.key(SDLK_ESCAPE);
    script.click(script.middleOf(script.find(".background button:nth-child(1)")));
    script.settle();
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
}
}

namespace
{
void showCropTool(Script & script, const std::string & name, const Save & save)
{
    const auto pull = [&](float x, float y, float right, float down) {
        const PixelRect canvas{0, 0, script.find("#photo")->GetBox().GetSize().x, script.find("#photo")->GetBox().GetSize().y};
        const model::Point from = script.onCrop(x, y);
        script.press(from);
        script.move({from.x + right * canvas.width, from.y + down * canvas.height}, true);
    };
    script.key(SDLK_C);
    script.settle();
    script.runFor(300);
    save("crop_start_" + name);
    pull(0.0f, 0.0f, 0.15f, 0.12f);
    script.runFor(300);
    save("crop_drag_" + name);
    script.release(script.onCrop(0.0f, 0.0f));
    script.settle();
    script.click(script.middleOf(script.find(".ratios button:nth-child(3)")));
    script.enter("angle", "-6.5");
    script.key(SDLK_RETURN);
    script.settle();
    save("crop_angle_" + name);
    script.click(script.middleOf(script.find(".turns .right")));
    script.settle();
    script.move(script.middleOf(script.find(".turns .right")));
    script.runFor(900);
    save("crop_turned_" + name);
    script.key(SDLK_RETURN);
    script.settle();
    save("crop_done_" + name);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
}
}

namespace
{
void showPresets(Application & application, Script & script, const std::string & name, const Save & save)
{
    Dialogs & dialogs = application.dialogs();
    const auto open = [&] {
        script.click(script.middleOf(script.find("#presets-button")));
        script.waitUntil([&] { return dialogs.isMenu(); });
        script.settle();
    };
    const auto choose = [&](int item) {
        script.click(script.middleOf(dialogs.document().QuerySelector(std::format("#menu > div:nth-child({}) button", item))));
        script.waitUntil([&] { return dialogs.isDialog(); });
        script.settle();
    };
    open();
    save("presets_empty_" + name);
    script.key(SDLK_ESCAPE);
    const model::PhotoId photo = application.editor().document()->photo();
    const std::vector<std::string> names{"\u0150szi erd\u0151", "Portr\u00E9, l\u00E1gy f\u00E9ny", "Velvia"};
    for (const std::string & preset : names)
        core::savePreset(application.workspace(), photo, preset, core::usualPresetSettings(), true, nullptr);
    script.settle();
    script.runFor(100);
    open();
    save("presets_" + name);
    choose(4);
    script.type("Velvia");
    save("preset_save_" + name);
    script.key(SDLK_RETURN);
    script.runFor(300);
    save("preset_taken_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    open();
    choose(5);
    script.click(script.middleOf(dialogs.document().QuerySelector(".setting .opener")));
    save("preset_manage_" + name);
    choose(1);
    save("preset_rename_" + name);
    script.key(SDLK_ESCAPE);
    script.waitUntil([&] { return dialogs.document().QuerySelector(".setting .opener") != nullptr; });
    script.settle();
    script.click(script.middleOf(dialogs.document().QuerySelector(".setting .opener")));
    script.settle();
    choose(2);
    save("preset_delete_" + name);
    script.key(SDLK_ESCAPE);
    script.waitUntil([&] { return dialogs.document().QuerySelector(".setting .opener") != nullptr; });
    script.settle();
    script.key(SDLK_ESCAPE);
    for (const std::string & preset : names)
        core::deletePreset(application.workspace(), preset, nullptr);
    script.settle();
    script.runFor(100);
}
}

namespace
{
void showHistory(Application & application, Script & script, const std::string & name, const Save & save)
{
    Editor & editor = application.editor();
    const size_t start = editor.document()->history().position();
    editor.set(model::ParamId::temperature, 5200.0f);
    editor.set(model::ParamId::noise_reduction, std::string("off"));
    editor.turn(1);
    core::apply(application.workspace(), editor.document()->photo(), {{{model::ParamId::exposure, 0.3f}, {model::ParamId::contrast, 12.0f},
        {model::ParamId::shadows, 25.0f}, {model::ParamId::vibrance, 10.0f}}}, core::Operation::SetSeveral, core::Actor::Ai, nullptr);
    editor.reset(model::ParamId::temperature);
    editor.set(model::ParamId::crop, color::Crop{0.1f, 0.1f, 0.7f, 0.7f});
    script.settle();
    script.move(script.middleOf(script.find("#history-button")));
    script.runFor(900);
    save("history_tip_" + name);
    script.key(SDLK_H, SDL_KMOD_LCTRL);
    script.settle();
    script.click(script.middleOf(application.dialogs().document().QuerySelector("#menu > div:nth-child(3) button")));
    save("history_" + name);
    script.key(SDLK_ESCAPE);
    editor.goTo(start);
    script.settle();
}
}

int runScreenshots(Application & application, Script & script, const std::filesystem::path & folder, bool only_large)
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
    if (only_large)
    {
        for (const auto & [name, size, scale] : {std::tuple("100", model::Size{1600, 900}, 1.0f), {"125", model::Size{1920, 1200}, 1.25f}, {"small", model::Size{820, 520}, 1.0f}})
        {
            application.drawToImage(size, scale);
            showLargeView(application, script, name, save);
        }
        return 0;
    }
    const std::optional<std::filesystem::path> photo = application.editor().document() ?
        std::optional(application.editor().document()->photo().path) : std::nullopt;
    const bool has_photos = std::ranges::any_of(application.gallery().photos(),
        [](const GalleryPhoto & photo) { return photo.stamp.size > 1'000'000; });
    if (photo)
        for (const auto & [name, size, scale] : {std::tuple("100", model::Size{1600, 900}, 1.0f),
                 {"200", model::Size{3200, 1800}, 2.0f}, {"small", model::Size{820, 520}, 1.0f}})
        {
            application.drawToImage(size, scale);
            showLooks(application, script, name, save);
            if (const auto scene = photo->parent_path().parent_path(); std::filesystem::exists(scene / "refused"))
                showLookProblems(application, script, name, scene, save);
        }
    if (photo)
        script.click(script.middleOf(script.find(".section[section=\"curve\"] .fold")));
    for (const auto & [name, size, scale] : {std::tuple("100", model::Size{1600, 900}, 1.0f),
                                             std::tuple("200", model::Size{3200, 1800}, 2.0f)})
    {
        application.drawToImage(size, scale);
        if (application.isInGallery() && application.gallery().folder())
        {
            if (has_photos)
            {
                showJpeg(application, script, name, save);
                showFilters(application, script, name, save);
                showFileDialogs(application, script, name, save);
                showSelection(application, script, name, save);
                showImport(application, script, name, save);
            }
            showGallery(application, script, name, save);
            continue;
        }
        save(std::string(photo ? "photo_" : "empty_") + name);
        if (!photo)
        {
            showSettings(application, script, name, save);
            continue;
        }
        script.press(script.onThumb("exposure"));
        script.move(script.onRail("exposure", 0.54f), true);
        script.runFor(300);
        script.waitUntil([&] { return application.shownPicture() == application.requestedPicture(); });
        const model::Image drag = application.graphics().screen().readImage();
        script.release(script.onRail("exposure", 0.54f));
        script.settle();
        script.move(script.middleOf(script.find(".tools .bare:nth-child(2)")));
        script.runFor(900);
        application.editor().showNotice(couldNotSave({"IMG_0001.CR2"}));
        save(std::string("edited_") + name);
        application.editor().dismissNotice();
        script.key(SDLK_Y);
        script.move(script.middleOf(script.find(".zoombar .compare")));
        script.runFor(900);
        save(std::string("before_") + name);
        script.key(SDLK_Y);
        script.settle();
        showComparison(application, script, name, save);
        showPresets(application, script, name, save);
        showHistory(application, script, name, save);
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.click(script.middleOf(script.find(".zoombar .full")));
        script.settle();
        script.click(script.middleOf(script.control("tint")->QuerySelector("input")));
        script.runFor(300);
        save(std::string("zoomed_") + name);
        script.key(SDLK_ESCAPE);
        script.key(SDLK_0, SDL_KMOD_LCTRL);
        script.rightClick(script.middleOf(script.find("#photo")));
        script.settle();
        save("menu_editor_" + std::string(name));
        script.key(SDLK_ESCAPE);
        showExport(application, script, name, save);
        showPhotoTools(script, name, save);
        showSpots(application, script, [&](const std::string & part) { save(part + "_" + name); });
        showCropTool(script, name, save);
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
    }
    if (!photo)
    {
        application.drawToImage(model::Size{820, 520});
        showSettings(application, script, "small", save);
    }
    else
    {
        application.drawToImage(model::Size{820, 520});
        save("photo_small");
        showComparison(application, script, "small", save);
        showExport(application, script, "small", save);
        showCropTool(script, "small", save);
        script.wheel(-20, script.onThumb("exposure"));
        script.runFor(600);
        save("photo_small_scrolled");
        script.click(script.middleOf(script.find(".help-button[topic=\"curve\"]")));
        script.settle();
        save("help_small");
        script.key(SDLK_ESCAPE);
        script.key(SDLK_W);
        application.editor().showNotice(couldNotSave({"IMG_0001.CR2"}));
        script.settle();
        script.move(script.middleOf(script.find(".tools .tool:nth-child(5)")));
        script.runFor(900);
        save("reset_small");
        script.key(SDLK_ESCAPE);
    }
    if (application.gallery().folder() && application.isInGallery())
    {
        application.drawToImage(model::Size{820, 520});
        save("gallery_small");
        script.key(SDLK_I);
        save("info_small");
        script.key(SDLK_I);
        script.settle();
        if (has_photos)
        {
            showFilters(application, script, "small", save);
            showFileDialogs(application, script, "small", save);
            showSelection(application, script, "small", save);
            showImport(application, script, "small", save);
        }
        script.click(script.middleOf(script.find("#language-button")));
        script.settle();
        save("languages_small");
        script.key(SDLK_ESCAPE);
        script.key(SDLK_B, SDL_KMOD_LCTRL);
        save("gallery_small_no_panel");
        script.key(SDLK_B, SDL_KMOD_LCTRL);
        script.settle();
    }
    return 0;
}
}
