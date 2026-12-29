#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <common/program.h>
#include <core/file_system.h>
#include <core/picture_tools.h>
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

std::string marks(const Gallery & gallery)
{
    std::string text;
    for (const int photo : gallery.shown())
    {
        const core::Mark & mark = gallery.photos()[size_t(photo)].mark;
        text += std::format("{}{}", mark.rating, mark.flag == core::Flag::Picked ? 'p' : mark.flag == core::Flag::Rejected ? 'x' : '-');
    }
    return text;
}

void print(const char * name, std::vector<double> times)
{
    std::ranges::sort(times);
    if (!times.empty())
        std::printf("%s: median %.0f ms, longest %.0f ms, %zu times\n", name, times[times.size() / 2], times.back(), times.size());
}
}

void checkLargeView(Application & application, Script & script, Report & report)
{
    Gallery & gallery = application.gallery();
    const fs::path root = *gallery.folder(), folder = root / "large check";
    const PhotoSort sorting = gallery.sorting();
    const fs::path source = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder / "tile");
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    const auto open = [&](const fs::path & place) {
        application.open(place);
        script.waitUntil([&] { return gallery.folder() && isSamePath(*gallery.folder(), place) && !gallery.isListing(); });
        script.settle();
    };
    const auto press = [&](SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) {
        script.key(key, modifiers);
        script.settle();
    };
    SDL_SetWindowSize(application.window(), 900, 700);
    SDL_SyncWindow(application.window());
    open(folder);
    gallery.sort({SortBy::Name, false});
    gallery.visitTile(0);
    press(SDLK_SPACE);
    report.check("Space does nothing on a folder", !application.large().isOpen());
    gallery.select(gallery.shown()[0]);
    gallery.selectAll();
    gallery.filter({.flags = {core::Flag::None}});
    press(SDLK_SPACE);
    const bool is_open = application.large().isOpen() && application.large().showsPreview() && gallery.selectedCount() == 4 &&
        application.large().filmstrip().photos().size() == 4;
    press(SDLK_4);
    press(SDLK_X);
    report.check("Space shows the stored picture, and marks go only to this photo", is_open && marks(gallery) == "4x0-0-0-", marks(gallery));
    script.runFor(400);
    report.check("the photo stays, although it does not fit the filter any more", gallery.current() == gallery.shown()[0] &&
        gallery.shown().size() == 4);
    press(SDLK_RIGHT);
    press(SDLK_DOWN);
    press(SDLK_P);
    script.click(script.middleOf(script.find("#large .reject")));
    script.settle();
    report.check("arrow keys go on, and the strip changes the flag", marks(gallery) == "4x0-0x0-" &&
        script.find("#large .position")->GetInnerRML() == "3 of 4", marks(gallery));
    press(SDLK_LEFT);
    press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("Ctrl+Z goes to the photo that it changes", gallery.current() == gallery.shown()[2] && marks(gallery) == "4x0-0p0-");
    press(SDLK_N, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    report.check("a new folder is possible only in the gallery", !application.dialogs().isOpen() && application.large().isOpen());
    script.runFor(500);
    const int frames = application.framesDrawn();
    script.runFor(1500);
    report.check("nothing is drawn at rest", application.framesDrawn() == frames, std::format("{} frames", application.framesDrawn() - frames));
    const std::vector<int> before = gallery.shown();
    press(SDLK_ESCAPE);
    report.check("Escape makes the order again and goes to the neighbour", !application.large().isOpen() && !application.editor().notice() &&
        gallery.shown() == std::vector{before[1], before[3]} && gallery.current() == before[3]);
    script.move(script.middleOf(application.ui().gallery().elementOf(before[1])));
    script.settle();
    const model::Point button = script.middleOf(application.ui().gallery().elementOf(before[1])->QuerySelector(".enlarge"));
    script.click(button);
    script.settle();
    const bool by_button = application.large().isOpen() && gallery.current() == before[1];
    script.move(script.middleOf(script.find("#large-top")));
    script.settle();
    const bool shows_buttons = script.find("#large-top .close")->IsVisible(true);
    script.click(script.middleOf(script.find("#large-top .back")));
    script.settle();
    report.check("the top edge shows the buttons of the window, and Gallery closes the view", shows_buttons && !application.large().isOpen());
    press(SDLK_SPACE);
    press(SDLK_G);
    const bool closed = !application.large().isOpen() && application.isInGallery();
    press(SDLK_SPACE);
    const Filmstrip & film = application.large().filmstrip();
    const int second = gallery.shown()[1];
    const model::Point clicked = script.middleOf(film.elementOf(second));
    script.click(clicked);
    script.settle();
    const model::Point marked = script.middleOf(film.elementOf(second));
    report.check("a click in the filmstrip goes to that photo, and it stays where it is", gallery.current() == second &&
        film.elementOf(second)->IsClassSet("current") && std::abs(clicked.x - marked.x) <= 1.0f);
    const auto placeOf = [&] { return script.middleOf(film.elementOf(second)).x; };
    script.wheel(-1.0f, clicked);
    script.settle();
    const float after_down = placeOf();
    script.wheel(1.0f, clicked);
    script.settle();
    const float back = placeOf();
    script.wheel(0.0f, clicked, 1.0f);
    script.settle();
    const float after_right = placeOf();
    script.wheel(0.0f, clicked, -1.0f);
    script.settle();
    report.check("two fingers on a touchpad scroll it sideways", std::abs(after_right - after_down) <= 1.0f && std::abs(placeOf() - back) <= 1.0f,
        std::format("{} {}", after_right, placeOf()));
    report.check("the wheel scrolls the filmstrip, and the large photo stays", after_down < marked.x - 10.0f &&
        std::abs(placeOf() - marked.x) <= 1.0f && gallery.current() == second, std::format("{} {} {}", marked.x, after_down, placeOf()));
    press(SDLK_F);
    press(SDLK_SPACE);
    press(SDLK_SPACE);
    const bool stays_hidden = application.large().isOpen() && film.photos().empty() && !script.find("#filmstrip")->IsVisible(true) &&
        !application.explorer().settings().filmstrip_shown;
    script.click(script.middleOf(script.find("#large .film")));
    script.settle();
    report.check("F hides the filmstrip, it stays hidden, and the button brings it back", stays_hidden && !film.photos().empty() &&
        application.explorer().settings().filmstrip_shown);
    const LargeView & large = application.large();
    const auto onLarge = [&](float x, float y) {
        Rml::Element * canvas = script.find("#large-photo");
        const Rml::Vector2f corner = canvas->GetAbsoluteOffset(Rml::BoxArea::Content), size = canvas->GetBox().GetSize();
        return model::Point{corner.x + size.x * x, corner.y + size.y * y};
    };
    const model::Point first = *large.view().photoPoint(large.onCanvas(onLarge(0.4f, 0.4f)));
    const model::Point last = *large.view().photoPoint(large.onCanvas(onLarge(0.6f, 0.6f)));
    script.startDrag(onLarge(0.4f, 0.4f), onLarge(0.6f, 0.6f), SDL_KMOD_LSHIFT);
    const bool has_frame = script.find("#zoom-frame")->IsVisible(true);
    press(SDLK_ESCAPE);
    script.release(onLarge(0.6f, 0.6f));
    script.settle();
    const bool is_cancelled = large.isOpen() && large.view().isFit() && !script.find("#zoom-frame")->IsVisible(true);
    script.startDrag(onLarge(0.4f, 0.4f), onLarge(0.402f, 0.41f), SDL_KMOD_LSHIFT);
    script.release(onLarge(0.402f, 0.41f));
    script.settle();
    const bool ignores_small = large.view().isFit();
    script.runFor(600);
    script.startDrag(onLarge(0.4f, 0.4f), onLarge(0.6f, 0.6f), SDL_KMOD_LSHIFT);
    script.release(onLarge(0.6f, 0.6f));
    script.settle();
    const model::Rect area = large.view().region();
    report.check("Shift and a drag zoom to the frame, a tiny one is ignored, and Esc cancels only the frame", has_frame && is_cancelled &&
        ignores_small && std::abs(area.x - first.x) < 0.01f && std::abs(area.y - first.y) < 0.01f &&
        std::abs(area.x + area.width - last.x) < 0.01f && std::abs(area.y + area.height - last.y) < 0.01f,
        std::format("{} {} {}, {:.3f} {:.3f} for {:.3f} {:.3f}", has_frame, is_cancelled, ignores_small, area.x, area.y, first.x, first.y));
    press(SDLK_Z);
    press(SDLK_Z);
    const bool is_stored = !large.view().isFit() && large.showsPreview() && !large.showsRendered();
    const model::Rect place = large.view().region();
    Rml::Element * map = script.find("#large .overview");
    const auto inMap = [&](float x, float y) {
        const Rml::Vector2f corner = map->GetAbsoluteOffset(Rml::BoxArea::Content), size = map->GetBox().GetSize();
        return model::Point{corner.x + size.x * x, corner.y + size.y * y};
    };
    const auto isFree = [&] {
        const Rml::Vector2f end = map->GetAbsoluteOffset(Rml::BoxArea::Border) + map->GetBox().GetSize(Rml::BoxArea::Border);
        const float below = script.find("#large-photo")->GetAbsoluteOffset(Rml::BoxArea::Border).y +
            script.find("#large-photo")->GetBox().GetSize(Rml::BoxArea::Border).y;
        return map->IsVisible(true) && end.y < below;
    };
    const int shown = gallery.current();
    const double zoom = large.view().zoom();
    const bool above_filmstrip = isFree();
    script.press(inMap(0.25f, 0.75f));
    script.settle();
    const model::Rect pressed = large.view().region();
    script.move(inMap(1.0f, 1.0f), true);
    script.release(inMap(1.0f, 1.0f));
    script.settle();
    const model::Rect dragged = large.view().region();
    script.runFor(600);
    script.click(inMap(0.5f, 0.5f));
    script.settle();
    report.check("a press and a drag in the map move the photo, and a click neither zooms nor changes it",
        above_filmstrip && std::abs(pressed.x + pressed.width * 0.5f - 0.25f) < 0.03f && std::abs(dragged.x + dragged.width - 1.0f) < 0.001f &&
        large.view().zoom() == zoom && gallery.current() == shown && large.view().region() == place,
        std::format("{:.3f} {:.3f}", pressed.x + pressed.width * 0.5f, dragged.x + dragged.width));
    press(SDLK_M);
    const bool is_hidden = !map->IsVisible(true);
    press(SDLK_M);
    press(SDLK_F);
    const bool without_filmstrip = isFree();
    press(SDLK_F);
    report.check("M hides the map, and it also has its place without the filmstrip", is_hidden && without_filmstrip && isFree());
    press(SDLK_LEFT);
    const bool stays = !large.view().isFit() && large.view().region() == place && map->IsVisible(true);
    script.click(script.middleOf(script.find("#large-photo")));
    script.settle();
    report.check("Z shows the stored picture at 100 %, the place stays for the next photo, and a click leads back",
        is_stored && stays && large.view().isFit(), std::format("{} {}", is_stored, stays));
    const model::PhotoId photo{gallery.photos()[size_t(gallery.current())].stamp.path};
    const model::EditPatch brighter{{{model::ParamId::exposure, 1.0f}}};
    application.workspace().submit({photo}, [&](core::Command & command) {
        command.finish(command.document().apply(brighter, core::actionOf(brighter), core::Actor::User).transform(
            [](const core::CommitResult &) { return core::CommandResult{true}; }));
    }, [](const auto &) {});
    script.waitUntil([&] { return gallery.photos()[size_t(gallery.current())].is_edited && large.showsRendered(); });
    script.settle();
    const bool is_whole = large.showsRendered() && !script.find("#large .badge")->IsVisible(true) &&
        script.find("#large .names .changed")->IsVisible(true);
    press(SDLK_Z);
    const bool has_detail = !large.view().isFit() && large.showsRendered();
    press(SDLK_Z);
    report.check("an edited photo has its mark and is rendered, as a whole and at 100 %", is_whole && has_detail,
        std::format("{} {}", is_whole, has_detail));
    script.click(script.middleOf(script.find("#large .follow")));
    script.settle();
    press(SDLK_HOME);
    const int marked_photo = gallery.current();
    press(SDLK_3);
    report.check("with the button on, stars lead to the next photo", gallery.current() == gallery.shown()[1] &&
        gallery.photos()[size_t(marked_photo)].mark.rating == 3);
    script.click(script.middleOf(script.find("#large .follow")));
    script.settle();
    press(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    report.check("the button on the cell opens it, G closes it, Enter goes to the editor", by_button && closed &&
        !application.isInGallery() && !application.large().isOpen(), by_button ? "" : "the button");
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    gallery.filter({});
    open(root);
    gallery.sort(sorting);
    fs::remove_all(folder, ignored);
}

int measureLargeView(Application & application, Script & script)
{
    LargeView & large = application.large();
    Gallery & gallery = application.gallery();
    script.waitUntil([&] { return !gallery.isListing(); }, 60000.0);
    script.settle();
    const auto press = [&](SDL_Keycode key) {
        script.key(key);
        script.settle();
    };
    const auto measure = [&](SDL_Keycode key) {
        const int before = large.isOpen() ? gallery.current() : -1;
        int frames = application.framesDrawn();
        const double start = now();
        script.key(key);
        script.waitUntil([&] {
            if (gallery.current() == before || !large.isShown())
                frames = application.framesDrawn();
            return application.framesDrawn() > frames;
        });
        application.graphics().screen().waitForFrame();
        return now() - start;
    };
    std::vector<double> opened, ahead, fresh, held, without, zoomed, zoomed_without;
    script.goToFirstPhoto();
    script.settle();
    const int count = int(gallery.shown().size());
    for (int i = 0; i + 1 < count; ++i)
    {
        opened.push_back(measure(SDLK_SPACE));
        script.settle();
        script.key(SDLK_ESCAPE);
        script.settle();
        script.key(SDLK_RIGHT);
        script.settle();
    }
    script.goToFirstPhoto();
    script.key(SDLK_SPACE);
    script.settle();
    for (int i = 0; i + 1 < count; ++i)
    {
        ahead.push_back(measure(SDLK_RIGHT));
        script.settle();
    }
    const auto hold = [&](std::vector<double> & times) {
        press(SDLK_HOME);
        for (int i = 0; i + 1 < count; ++i)
        {
            const int before = application.framesDrawn();
            const double start = now();
            script.key(SDLK_RIGHT);
            script.waitUntil([&] { return application.framesDrawn() > before; });
            application.graphics().screen().waitForFrame();
            times.push_back(now() - start);
        }
        script.settle();
    };
    hold(held);
    press(SDLK_F);
    hold(without);
    press(SDLK_F);
    for (int i = 0; i + 2 < count; i += 2)
    {
        for (const SDL_Keycode key : {SDLK_LEFT, SDLK_LEFT})
        {
            measure(key);
            script.settle();
        }
        fresh.push_back(measure(SDLK_RIGHT));
        script.settle();
    }
    const auto stepZoomed = [&](std::vector<double> & times) {
        press(SDLK_HOME);
        for (int i = 0; i + 1 < count; ++i)
        {
            times.push_back(measure(SDLK_RIGHT));
            script.settle();
        }
    };
    press(SDLK_Z);
    stepZoomed(zoomed);
    press(SDLK_M);
    stepZoomed(zoomed_without);
    press(SDLK_M);
    press(SDLK_Z);
    const model::Size size = application.graphics().screen().size();
    std::printf("Window: %d x %d\n", size.width, size.height);
    print("Open", opened);
    print("Next photo, read ahead", ahead);
    print("Next photo, not read ahead", fresh);
    print("Next photo at 100 % with the map", zoomed);
    print("Next photo at 100 % without the map", zoomed_without);
    print("Frame of a held key", held);
    print("Frame of a held key without the filmstrip", without);
    const int frames = application.framesDrawn();
    script.runFor(5000);
    std::printf("5 s at rest: %d frames\n", application.framesDrawn() - frames);
    return 0;
}

int measurePreviews(const fs::path & folder)
{
    const auto source = common::openPhotoFiles(std::make_shared<core::DiskFileSystem>());
    const auto time = [](const auto & function) {
        const auto start = std::chrono::steady_clock::now();
        function();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    std::vector<fs::path> cameras{folder};
    std::error_code ignored;
    for (const fs::directory_entry & entry : fs::directory_iterator(folder, ignored))
        if (entry.is_directory())
            cameras.push_back(entry.path());
    std::ranges::sort(cameras);
    std::printf("Camera, sensor, largest preview, colours; ms: info, preview for the first time, again, for 3840 pixels, colours\n");
    for (const fs::path & camera : cameras)
    {
        std::vector<fs::path> photos;
        for (const fs::directory_entry & entry : fs::directory_iterator(camera, ignored))
            if (entry.is_regular_file())
                photos.push_back(entry.path());
        std::ranges::sort(photos);
        int count = 0;
        for (const fs::path & photo : photos)
        {
            if (count == 2)
                break;
            model::Result<model::PhotoInfo> info;
            model::Result<model::Image> preview;
            const auto read = [&](int32_t width) { return time([&] { preview = source->readPreview({photo}, width); }); };
            const double info_time = time([&] { info = source->readInfo({photo}); });
            if (!info)
                continue;
            ++count;
            const double first = read(info->sensor.size.width), again = read(info->sensor.size.width);
            if (!preview)
            {
                std::printf("%s: %s\n", info->metadata.model.c_str(), preview.error().message.c_str());
                continue;
            }
            const model::Size size = preview->size;
            const double colours = time([&] { preview = core::srgbFromAdobe(std::move(*preview)); });
            const double for_window = read(3840);
            std::printf("%s, %d x %d, %d x %d, %s; %.0f, %.0f, %.0f, %.0f, %.0f\n", info->metadata.model.c_str(),
                info->sensor.size.width, info->sensor.size.height, size.width, size.height,
                !info->preview_colours ? "unknown" : *info->preview_colours == model::PreviewColours::AdobeRgb ? "Adobe RGB" : "sRGB",
                info_time, first, again, for_window, colours);
        }
    }
    return 0;
}

void showLargeView(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    script.goToFirstPhoto();
    script.settle();
    script.move(script.middleOf(application.ui().gallery().elementOf(application.gallery().current())));
    save("large_button_" + name);
    script.key(SDLK_SPACE);
    for (size_t i = 0; i < application.gallery().shown().size(); ++i)
    {
        save(std::format("large_{}_{}", i + 1, name));
        script.key(SDLK_Z);
        save(std::format("large_{}_zoom_{}", i + 1, name));
        script.key(SDLK_Z);
        script.settle();
        script.key(SDLK_RIGHT);
    }
    script.key(SDLK_HOME);
    script.settle();
    script.move(script.middleOf(script.find("#large-top")));
    save("large_window_buttons_" + name);
    script.key(SDLK_F);
    save("large_no_filmstrip_" + name);
    script.key(SDLK_I);
    save("large_photo_only_" + name);
    script.key(SDLK_F);
    save("large_no_details_" + name);
    script.key(SDLK_I);
    script.settle();
    for (const SDL_Keycode key : {SDLK_4, SDLK_P, SDLK_LEFT, SDLK_2, SDLK_X})
    {
        script.key(key);
        script.settle();
    }
    script.key(SDLK_F2);
    save("large_rename_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    script.rightClick(script.middleOf(script.find("#large-photo")));
    save("large_menu_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    script.key(SDLK_N, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    save("large_marks_and_notice_" + name);
    for (int i = 0; i < 4; ++i)
    {
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
    }
    application.editor().dismissNotice();
    script.key(SDLK_ESCAPE);
    script.settle();
}
}
