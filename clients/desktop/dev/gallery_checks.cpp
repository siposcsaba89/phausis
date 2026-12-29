#include "dev/script.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <rawio/jpeg_files.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

model::Point middleOfGrid(Script & script)
{
    return script.middleOf(script.find("#gallery"));
}

struct Scroll
{
    std::vector<double> frames;
    int empty = 0;
    int visible = 0;
    int longest_empty = 0;
};

/// Four rows for each frame of 16 ms, like a strong turn of a free wheel.
Scroll scrollThrough(Application & application, Script & script, float steps)
{
    Scroll result;
    GalleryView & view = application.ui().gallery();
    const model::Point middle = middleOfGrid(script);
    for (int i = 0; i < 180; ++i)
    {
        script.wheel(steps, middle);
        const double start = now();
        const int before = application.framesDrawn();
        application.step(std::chrono::duration<double, std::milli>(0.0));
        if (application.framesDrawn() > before)
            result.frames.push_back(now() - start);
        const int empty = view.missing(application.gallery());
        result.empty += empty;
        result.visible += view.visible();
        result.longest_empty = std::max(result.longest_empty, empty);
        script.runFor(std::max(0.0, 16.0 - (now() - start)));
    }
    return result;
}

void print(const char * name, Scroll scroll)
{
    std::ranges::sort(scroll.frames);
    const auto at = [&](size_t percent) { return scroll.frames[(scroll.frames.size() - 1) * percent / 100]; };
    std::printf("%s: %zu frames, median %.1f ms, 95 %% %.1f ms, longest %.1f ms, %.1f %% of the visible cells empty, "
        "at most %d\n", name, scroll.frames.size(), at(50), at(95), at(100),
        100.0 * scroll.empty / std::max(1, scroll.visible), scroll.longest_empty);
}

void checkTitleBar(Application & application, Script & script, Report & report, const std::string & name)
{
    const auto leftOf = [&](const char * selector) {
        return script.find(selector)->GetAbsoluteOffset(Rml::BoxArea::Border).x;
    };
    const auto rightOf = [&](const char * selector) {
        return leftOf(selector) + script.find(selector)->GetBox().GetSize(Rml::BoxArea::Border).x;
    };
    std::string problems;
    for (int width = 820; width <= 2060; width += 20)
    {
        SDL_SetWindowSize(application.window(), width, 500);
        SDL_SyncWindow(application.window());
        script.settle();
        const char * tools = application.isInGallery() ? ".tools:nth-child(1)" : ".tools:nth-child(2)";
        const float end = float(application.ui().context().GetDimensions().x);
        if (rightOf(".window-buttons") > end + 0.5f || leftOf(tools) < rightOf(".segments") ||
            rightOf(tools) > leftOf(".window-buttons"))
            problems += std::format("{} ", width);
    }
    report.check("everything in the title bar has room, " + name, problems.empty(), problems);
    SDL_SetWindowSize(application.window(), 900, 500);
    SDL_SyncWindow(application.window());
    script.settle();
}

void checkSelectionBar(Application & application, Script & script, Report & report, const std::string & name)
{
    const auto leftOf = [&](const char * selector) {
        return script.find(selector)->GetAbsoluteOffset(Rml::BoxArea::Border).x;
    };
    const auto rightOf = [&](const char * selector) {
        return leftOf(selector) + script.find(selector)->GetBox().GetSize(Rml::BoxArea::Border).x;
    };
    const auto isShown = [&](const char * selector) { return script.find(selector)->IsVisible(true); };
    script.key(SDLK_A, SDL_KMOD_LCTRL);
    std::string problems;
    for (const bool with_info : {false, true})
    {
        for (int width = 820; width <= 1640; width += 20)
        {
            SDL_SetWindowSize(application.window(), width, 500);
            SDL_SyncWindow(application.window());
            script.settle();
            const float start = isShown(".sorting") ? rightOf(".sorting") : leftOf(".footer");
            const float end = isShown(".size") ? leftOf(".size") : rightOf(".footer");
            if (!isShown("#selection") || leftOf("#selection") < start || rightOf("#selection .clear") > end ||
                (isShown(".size") && rightOf(".size") > rightOf(".footer")))
                problems += std::format("{}{} ", width, with_info ? " with the photo data" : "");
        }
        application.explorer().toggleInfo();
        script.settle();
    }
    report.check("the bar for the selected photos has room, " + name, problems.empty(), problems);
    script.key(SDLK_ESCAPE);
    script.settle();
}

void checkLanguages(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    FolderTree & tree = application.explorer().tree();
    const auto choose = [&](int row) {
        script.click(script.middleOf(script.find("#language-button")));
        script.settle();
        script.click(script.middleOf(application.dialogs().document().QuerySelector(
            std::format("#menu div:nth-child({}) button", row))));
        script.settle();
    };
    const auto placeholder = [&] { return script.find("#search")->GetAttribute<Rml::String>("placeholder", ""); };
    SDL_SetWindowSize(application.window(), 900, 500);
    SDL_SyncWindow(application.window());
    script.settle();
    script.goToFirstPhoto();
    script.settle();
    while (gallery.photos()[size_t(gallery.current())].stamp.size < 1'000'000)
        gallery.select(*gallery.neighbour(1));
    script.wheel(-2, middleOfGrid(script));
    script.runFor(600);
    script.settle();
    const float top = script.find("#gallery")->GetScrollTop();
    const float tree_top = script.find("#tree")->GetScrollTop();
    const float width = application.ui().gallery().cellWidth();
    const int selected = gallery.current();
    const uint64_t list = gallery.listNumber();
    const uint64_t number = tree.number();
    const model::PhotoId photo = application.editor().document()->photo();
    const auto is_same = [&] {
        return std::abs(script.find("#gallery")->GetScrollTop() - top) < 1.0f && gallery.current() == selected &&
            std::abs(script.find("#tree")->GetScrollTop() - tree_top) < 1.0f && gallery.listNumber() == list &&
            tree.number() == number && application.ui().gallery().cellWidth() == width &&
            application.editor().document()->photo() == photo && application.isInGallery();
    };
    const std::string english = placeholder();
    choose(3);
    const std::string hungarian = placeholder();
    report.check("another language keeps the place", top > 0.0f && is_same() && hungarian != english,
        std::format("{}, at {} and {} px", hungarian, script.find("#gallery")->GetScrollTop(),
            script.find("#tree")->GetScrollTop()));
    checkSelectionBar(application, script, report, "in Hungarian");
    checkTitleBar(application, script, report, "gallery in Hungarian");
    script.key(SDLK_E);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    script.press(script.onThumb("exposure"));
    script.move(script.onRail("exposure", 0.6f), true);
    script.release(script.onRail("exposure", 0.6f));
    script.settle();
    report.check("the editor works in the new language", script.textOf("exposure").starts_with("+2,0") &&
        script.find("#photo")->IsClassSet("ready"), script.textOf("exposure"));
    checkTitleBar(application, script, report, "editor in Hungarian");
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    script.key(SDLK_G);
    script.settle();
    choose(2);
    report.check("and back to English", placeholder() == english);
    checkSelectionBar(application, script, report, "in English");
    checkTitleBar(application, script, report, "gallery in English");
    script.key(SDLK_E);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    checkTitleBar(application, script, report, "editor in English");
    script.key(SDLK_G);
    script.settle();
}

void checkPhotoData(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    const auto is_photo = [&] { return gallery.photos()[size_t(gallery.current())].stamp.size > 1'000'000; };
    const auto is_open = [&] { return script.find("#info")->IsVisible(true); };
    const auto name = [&] { return script.find("#info .name")->GetInnerRML(); };
    const auto nameOfSelected = [&] { return gallery.photos()[size_t(gallery.current())].name; };
    const auto values = [&] {
        Rml::ElementList elements;
        script.find("#info")->QuerySelectorAll(elements, ".value");
        std::string text;
        for (const Rml::Element * element : elements)
            if (element->IsVisible(true))
                text += element->GetInnerRML() + " | ";
        return text;
    };
    script.goToFirstPhoto();
    script.settle();
    while (!is_photo())
        gallery.select(*gallery.neighbour(1));
    script.settle();
    const auto read = application.workspace().services().source->readInfo({gallery.photos()[size_t(gallery.current())].stamp.path});
    const std::string camera = read ? read->metadata.model : "a photo that can be read";
    const bool was_open = is_open();
    script.key(SDLK_I);
    script.settle();
    report.check("I opens the data of the selected photo", !was_open && is_open() && name() == nameOfSelected() &&
        values().contains(camera) && values().contains("1/") && values().contains(" MB"), values());
    const int frames = application.framesDrawn();
    script.runFor(2000);
    report.check("the open data panel draws nothing", application.framesDrawn() == frames,
        std::format("{} frames", application.framesDrawn() - frames));
    script.key(SDLK_RIGHT);
    script.settle();
    report.check("it follows the selection", is_open() && name() == nameOfSelected());
    if (const auto broken = std::ranges::find(gallery.photos(), "broken.CR2", &GalleryPhoto::name);
        broken != gallery.photos().end())
    {
        gallery.select(int(broken - gallery.photos().begin()));
        script.settle();
        report.check("a photo that cannot be read shows only what is known", name() == "broken.CR2" &&
            !values().contains("Canon") && values().contains(" MB"), values());
    }
    Rml::Element * button = script.find(".info-button");
    script.click(script.middleOf(button));
    script.settle();
    const bool closed = !is_open() && !application.explorer().settings().info_shown;
    application.ui().document().Focus();
    button->Focus(true);
    script.key(SDLK_RETURN);
    script.settle();
    report.check("the button closes and opens it, also with Enter", closed && is_open());
    script.key(SDLK_I);
    script.settle();
    button->Blur();
}
}

namespace
{
void checkGrid(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    Editor & editor = application.editor();
    GalleryView & view = application.ui().gallery();
    const auto scrollTop = [&] { return script.find("#gallery")->GetScrollTop(); };
    const auto nameOfSelected = [&] {
        return gallery.current() < 0 ? std::string() :
            core::toUtf8(gallery.photos()[size_t(gallery.current())].stamp.path.filename());
    };

    report.check("a folder opens in the gallery", application.isInGallery() && !gallery.shown().empty(),
        std::format("{} photos", gallery.shown().size()));
    const auto unreadable = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.path.filename() == "broken.CR2";
    });
    script.goToFirstPhoto();
    report.check("a file that cannot be read has a placeholder", unreadable == gallery.photos().end() ||
        script.find(".card.unreadable .broken"));

    SDL_SetWindowSize(application.window(), 700, 500);
    SDL_SyncWindow(application.window());
    script.settle();
    script.goToFirstPhoto();
    script.settle();
    report.check("Home selects the first photo", gallery.positionOf(gallery.current()) == 0);
    script.key(SDLK_RIGHT);
    script.settle();
    report.check("an arrow key moves the selection", gallery.positionOf(gallery.current()) == 1);
    script.key(SDLK_END);
    script.settle();
    const float top = scrollTop();
    report.check("End scrolls to the last photo", top > 0.0f &&
        gallery.positionOf(gallery.current()) == int(gallery.shown().size()) - 1, std::format("at {} px", top));

    while (gallery.current() >= 0 && gallery.positionOf(gallery.current()) > 0 &&
        gallery.photos()[size_t(gallery.current())].stamp.size < 1'000'000)
        gallery.select(*gallery.neighbour(-1));
    const int photo = gallery.current();
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    report.check("Enter opens it in the editor", !application.isInGallery() && editor.document() &&
        editor.document()->photo().path == gallery.photos()[size_t(photo)].stamp.path, nameOfSelected());
    const int version = gallery.photos()[size_t(photo)].version;
    editor.reset(model::ParamId::exposure);
    script.press(script.onThumb("exposure"));
    script.move(script.onRail("exposure", 0.7f), true);
    script.release(script.onRail("exposure", 0.7f));
    script.settle();
    script.key(SDLK_G);
    script.settle();
    report.check("G goes back to the same place", application.isInGallery() && std::abs(scrollTop() - top) < 1.0f,
        std::format("at {} px", scrollTop()));
    report.check("an edit makes a new thumbnail", gallery.photos()[size_t(photo)].version > version &&
        gallery.photos()[size_t(photo)].is_edited && view.missing(gallery) == 0);
    script.key(SDLK_E);
    script.settle();
    report.check("E goes to the editor", !application.isInGallery());
    script.key(SDLK_G);
    script.settle();
    script.doubleClick(script.middleOf(view.elementOf(gallery.current())));
    script.waitUntil([&] { return !application.isInGallery(); });
    report.check("a double-click opens a photo in the editor", !application.isInGallery());
    script.key(SDLK_LEFT);
    script.waitUntil([&] { return gallery.current() != photo; });
    script.settle();
    report.check("an arrow key opens the photo before it", gallery.current() != photo && editor.document() &&
        editor.document()->photo().path == gallery.photos()[size_t(gallery.current())].stamp.path,
        nameOfSelected());

    script.key(SDLK_F, SDL_KMOD_LCTRL);
    script.settle();
    script.type(reinterpret_cast<const char *>(u8"\u0150SZ"));
    script.settle();
    report.check("a search with accents", gallery.shown().size() == 1, std::format("{} found", gallery.shown().size()));
    script.key(SDLK_G);
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Escape shows all photos again", gallery.shown().size() == gallery.photos().size());

    const uint64_t list = gallery.listNumber();
    static const std::string dropped = core::toUtf8(*gallery.folder());
    SDL_Event drop{};
    drop.type = SDL_EVENT_DROP_FILE;
    drop.drop.data = dropped.c_str();
    SDL_PushEvent(&drop);
    script.waitUntil([&] { return gallery.listNumber() != list; });
    script.settle();
    report.check("a dropped folder opens", gallery.listNumber() != list && !gallery.shown().empty());

    script.goToFirstPhoto();
    const model::Point card = script.middleOf(view.elementOf(gallery.shown().front()));
    gallery.openFolder(std::filesystem::path(*gallery.folder()));
    script.doubleClick(card); // the photos are gone, but this is not drawn yet
    script.settle();
    report.check("a click on a photo while another folder opens does nothing", application.isInGallery() && gallery.current() < 0);
}

void checkIdleThumbnails(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    const fs::path root = *gallery.folder(), folder = root / "idle check";
    const fs::path source = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    const auto open = [&](const fs::path & opened) {
        application.open(opened);
        script.waitUntil([&] { return gallery.folder() && isSamePath(*gallery.folder(), opened) && !gallery.isListing(); });
        script.settle();
    };
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder);
    const int count = application.ui().gallery().cells() * 5;
    for (int i = 0; i < count; ++i)
        fs::create_hard_link(source, folder / std::format("{:04}{}", i, core::toUtf8(source.extension())));
    open(folder);
    script.move(middleOfGrid(script));
    script.settle();
    const int frames = application.framesDrawn();
    const bool was_prepared = gallery.isPrepared();
    const bool is_prepared = script.waitUntil([&] { return gallery.isPrepared(); }, 15000.0);
    script.runFor(500);
    report.check("the other thumbnails are made while nothing happens, without a frame", !was_prepared && is_prepared &&
        application.framesDrawn() == frames, std::format("{} photos, {} at the start, {} at the end, {} frames",
            gallery.count(), was_prepared ? "ready" : "not ready", is_prepared ? "ready" : "not ready",
            application.framesDrawn() - frames));
    open(root);
    fs::remove_all(folder, ignored);
    script.waitUntil([&] { return !std::ranges::contains(gallery.tiles(), folder, &FolderTile::path); }); // it could have the cursor
    script.settle();
}

void checkOnePhoto(Application & application, Script & script, Report & report)
{
    checkIdleThumbnails(application, script, report);
    checkGrid(application, script, report);
    checkPhotoData(application, script, report);
    checkLanguages(application, script, report);
}
}

int runGalleryChecks(Application & application, Script & script, Part part)
{
    static constexpr std::array CHECKS{checkOnePhoto, checkExplorer, checkFiles, checkGalleryExport,
        checkSelection, checkMarks, checkFilterBar, checkImport, checkJpegPhotos, checkSettings, checkLooks, checkTiles, checkLargeView,
        checkLargeFiles, checkDays, checkBursts, checkSideBySide};
    Report report;
    if (std::ranges::none_of(application.gallery().photos(), [](const GalleryPhoto & photo) { return photo.stamp.size > 1'000'000; }))
    {
        report.check("the folder has a photo for the checks", false);
        return report.finish();
    }
    if (application.explorer().settings().info_shown)
        application.explorer().toggleInfo();
    SDL_SetWindowSize(application.window(), 700, 500);
    SDL_SyncWindow(application.window());
    script.settle();
    for (size_t i = part.first; i < CHECKS.size(); i += part.count)
        CHECKS[i](application, script, report);
    report.check("the UI files have no problems", application.ui().warnings() == 0,
        std::format("{} messages", application.ui().warnings()));
    return report.finish();
}

int runScrollCheck(Application & application, Script & script, bool prepares)
{
    script.waitUntil([&] { return !application.gallery().isListing(); }, 60000.0);
    script.waitUntil([&] { return application.isSettled(); }, 60000.0);
    std::printf("%zu photos, %d visible, %zu cells\n", application.gallery().photos().size(),
        application.ui().gallery().visible(), application.ui().gallery().cells());
    script.goToFirstPhoto();
    script.waitUntil([&] { return application.isSettled(); }, 60000.0);
    const double start = now();
    const int frames_before = application.framesDrawn();
    if (prepares)
        script.waitUntil([&] { return application.gallery().isPrepared(); }, 600000.0);
    std::printf("Waited %.1f s for the other thumbnails, %d frames\n", (now() - start) * 1e-3, application.framesDrawn() - frames_before);
    print("Down for the first time", scrollThrough(application, script, -3.0f));
    script.waitUntil([&] { return application.isSettled(); }, 60000.0);
    print("Up", scrollThrough(application, script, 3.0f));
    script.waitUntil([&] { return application.isSettled(); }, 60000.0);
    script.runFor(1000);
    const int frames = application.framesDrawn();
    script.runFor(10000);
    std::printf("Idle for 10 s: %d frames\n", application.framesDrawn() - frames);
    return 0;
}
}
