#include <dev/script.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <core/file_system.h>
#include <dev/report.h>
#include <gpu/free_memory.h>

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

class Beside
{
public:
    Beside(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    SideBySideView & view() const { return m_application.sideBySide(); }
    std::string stem(int photo) const
    {
        const std::string & name = gallery().photos()[size_t(photo)].name;
        return name.substr(0, name.rfind('.'));
    }
    int photo(const std::string & name) const
    {
        const auto & photos = gallery().photos();
        return int(std::ranges::find_if(photos, [&](const GalleryPhoto & photo) { return photo.name == name; }) - photos.begin());
    }
    /// The active one in brackets, then what is selected in the gallery.
    std::string state() const
    {
        if (!view().isOpen())
            return "closed";
        std::string text;
        for (size_t i = 0; i < view().photos().shown().size(); ++i)
            text += std::format("{}{}", text.empty() ? "" : " ", m_application.sideBySide().elementOf(i)->IsClassSet("active") ?
                "[" + stem(view().photos().shown()[i]) + "]" : stem(view().photos().shown()[i]));
        text += " |";
        for (const int photo : gallery().selection())
            text += " " + stem(photo);
        return text;
    }
    std::string marks() const
    {
        std::string text;
        for (const GalleryPhoto & photo : gallery().photos())
            text += std::format("{}{}{} ", photo.name.substr(0, 1), photo.mark.rating,
                photo.mark.flag == core::Flag::Picked ? "p" : photo.mark.flag == core::Flag::Rejected ? "x" : "");
        return text;
    }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    /// Waits so that it is no double click with the one before.
    void click(model::Point point, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.runFor(600);
        m_script.click(point, modifiers);
        m_script.settle();
    }
    void clickCard(const char * name, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        click(m_script.middleOf(m_application.ui().gallery().elementOf(photo(name))->QuerySelector("thumbnail")), modifiers);
    }
    model::Point middle(size_t place) const { return m_script.middleOf(view().elementOf(place)->QuerySelector(".area")); }
    std::string notice() const
    {
        const Message notice = m_application.editor().notice();
        return notice ? notice(m_application.texts()) : std::string();
    }
    Rml::ElementList menu() const
    {
        Rml::ElementList items;
        m_application.dialogs().document().QuerySelectorAll(items, "#menu button");
        return items;
    }
    bool choose(const char * item) const
    {
        const std::string label = m_application.texts()(item);
        for (Rml::Element * button : menu())
            if (button->GetInnerRML().contains(label))
            {
                m_script.click(m_script.middleOf(button));
                m_script.settle();
                return true;
            }
        return false;
    }
    /// The part of both photos that is visible is the same.
    bool isTogether() const
    {
        const View & one = view().photos().views().view(0), & other = view().photos().views().view(1);
        return std::abs(one.centre().x - other.centre().x) < 0.003f && std::abs(one.centre().y - other.centre().y) < 0.003f &&
            std::abs(one.zoom() * one.photo().width - other.zoom() * other.photo().width) < 2.0;
    }
private:
    Application & m_application;
    Script & m_script;
};

std::string filesOf(const fs::path & folder)
{
    std::vector<std::string> files;
    for (const auto & entry : fs::recursive_directory_iterator(folder))
        if (entry.path().extension() == ".CR2" || entry.is_directory())
            files.push_back(std::format("{} {}", core::toUtf8(entry.path().filename()), entry.is_directory() ? 0 : entry.file_size()));
    std::ranges::sort(files);
    std::string text;
    for (const std::string & file : files)
        text += file + ", ";
    return text;
}

void print(const char * name, std::vector<double> times)
{
    std::ranges::sort(times);
    if (!times.empty())
        std::printf("%s: median %.1f ms, 95 %% %.1f ms, longest %.1f ms, %zu frames\n", name, times[times.size() / 2],
            times[times.size() * 95 / 100], times.back(), times.size());
}
}

void checkSideBySide(Application & application, Script & script, Report & report)
{
    const Beside window(application, script);
    Gallery & gallery = window.gallery();
    const fs::path root = *gallery.folder(), folder = root / "side by side check";
    const PhotoSort sorting = gallery.sorting();
    const PhotoGrouping grouping = gallery.grouping();
    const fs::path source = std::ranges::find_if(gallery.photos(), [](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone && !photo.isJpeg();
    })->stamp.path;
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder);
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    const auto open = [&](const fs::path & place) {
        application.open(place);
        script.waitUntil([&] {
            return gallery.folder() && isSamePath(*gallery.folder(), place) && !gallery.isListing() && gallery.unknownCount() == 0;
        });
        script.settle();
    };
    SDL_SetWindowSize(application.window(), 1200, 800);
    SDL_SyncWindow(application.window());
    gallery.group({.is_on = false});
    gallery.sort({SortBy::Time, false});
    open(folder);
    const std::string files = filesOf(folder);
    const auto untouched = [&] { return filesOf(folder) == files && !application.dialogs().isDialog(); };

    window.clickCard("a.CR2");
    window.press(SDLK_C);
    report.check("with one photo a notice says what is possible", window.state() == "closed" &&
        window.notice() == application.texts()("beside.choose_photos"), window.notice());
    window.clickCard("c.CR2", SDL_KMOD_LCTRL);
    window.press(SDLK_C);
    report.check("C shows the two selected photos, and only the active one stays selected", window.state() == "a [c] | c", window.state());
    window.press(SDLK_LEFT);
    window.press(SDLK_4);
    window.press(SDLK_P);
    report.check("the arrow key chooses the active one, which alone gets stars and flags", window.state() == "[a] c | a" &&
        window.marks() == "a4p b0 c0 d0 ", window.marks());
    window.click(window.middle(1));
    const bool still_fits = window.view().view().isFit();
    window.press(SDLK_2);
    script.click(script.middleOf(script.find("#beside .marks .reject")));
    script.settle();
    report.check("a click chooses the other one, and the buttons are for it", window.state() == "a [c] | c" && still_fits &&
        window.marks() == "a4p b0 c2x d0 ", window.marks());
    window.press(SDLK_UP);
    window.press(SDLK_DOWN);
    report.check("with two photos Up and Down change nothing", window.state() == "a [c] | c", window.state());

    window.click(window.middle(1));
    report.check("a click on the active one shows both at 100 %", !window.view().view().isFit() && window.isTogether() &&
        std::abs(window.view().view().zoom() - 1.0) < 0.001, std::format("{:.3f}", window.view().view().zoom()));
    const model::Point before = window.view().photos().views().view(1).centre(), from = window.middle(0);
    script.press(from);
    script.move({from.x - 80.0f, from.y - 60.0f}, true);
    script.release({from.x - 80.0f, from.y - 60.0f});
    script.settle();
    const model::Point after = window.view().photos().views().view(1).centre();
    report.check("dragging one photo moves both, and chooses none", after.x > before.x && after.y > before.y && window.isTogether() &&
        window.state() == "a [c] | c", window.state());
    script.wheel(-2.0f, from);
    script.settle();
    report.check("the wheel zooms both", window.view().view().zoom() < 1.0 && window.isTogether(),
        std::format("{:.3f}", window.view().view().zoom()));
    Rml::Element * map = window.view().elementOf(1)->QuerySelector(".overview");
    const auto inMap = [&](float x, float y) {
        const Rml::Vector2f corner = map->GetAbsoluteOffset(Rml::BoxArea::Content), size = map->GetBox().GetSize();
        return model::Point{corner.x + size.x * x, corner.y + size.y * y};
    };
    const bool only_active = map->IsVisible(true) && !window.view().elementOf(0)->QuerySelector(".overview")->IsVisible(true);
    const double zoom = window.view().view().zoom();
    script.press(inMap(0.6f, 0.6f));
    script.settle();
    const model::Point pressed = window.view().photos().views().view(0).centre();
    script.move(inMap(0.0f, 0.0f), true);
    script.release(inMap(0.0f, 0.0f));
    script.settle();
    report.check("the map over the active photo moves both, and changes nothing else", only_active && std::abs(pressed.x - 0.6f) < 0.03f &&
        window.view().photos().views().view(0).region().x == 0.0f && window.isTogether() && window.view().view().zoom() == zoom &&
        window.state() == "a [c] | c", std::format("{:.3f} {}", pressed.x, window.state()));
    window.press(SDLK_M);
    const bool is_hidden = !map->IsVisible(true) && window.notice() != application.texts()("notice.not_side_by_side");
    window.press(SDLK_M);
    report.check("M hides the map and shows it again", is_hidden && map->IsVisible(true));
    window.press(SDLK_Z);
    report.check("Z shows the whole photos again", window.view().view().isFit(), "");
    const model::Point middle = window.middle(0);
    script.startDrag({middle.x - 40.0f, middle.y - 40.0f}, {middle.x + 40.0f, middle.y + 40.0f}, SDL_KMOD_LSHIFT);
    script.release({middle.x + 40.0f, middle.y + 40.0f});
    script.settle();
    report.check("Shift and a drag on one photo zoom both to the frame, and choose none", !window.view().view().isFit() && window.isTogether() &&
        window.state() == "a [c] | c" && std::abs(window.view().photos().views().view(1).centre().x - 0.5f) < 0.01f, window.state());
    window.press(SDLK_Z);

    const std::string state = window.state(), marks = window.marks();
    std::string reached;
    for (size_t i = 0; i < Action::COUNT; ++i)
    {
        const Action action = Action::at(i);
        if (worksSideBySide(action) || action == Action("recycle") || overlaps(action.info().scope, Scope::SideBySide) == false)
            continue;
        for (const Key & key : application.shared().keys.keysOf(action))
        {
            application.editor().dismissNotice();
            const SDL_Keymod control = key.with == With::Control || key.with == With::ControlShift || key.with == With::ControlAnyShift ?
                SDL_KMOD_LCTRL : SDL_KMOD_NONE;
            const SDL_Keymod shift = key.with == With::Shift || key.with == With::ControlShift ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE;
            window.press(SDL_Keycode(key.key), SDL_Keymod(control | shift));
            if (window.notice() != application.texts()("notice.not_side_by_side") || !untouched() || window.state() != state ||
                window.marks() != marks)
                reached += std::string(action.info().name) + " ";
        }
    }
    report.check("the keys of all other actions only give a notice", reached.empty(), reached);
    application.editor().dismissNotice();

    script.rightClick(window.middle(0));
    script.settle();
    std::string wrong;
    for (const char * item : {"menu.recycle", "menu.rename", "menu.move", "menu.export", "menu.paste_settings", "menu.reset_settings",
             "menu.copy_settings", "menu.presets", "menu.show_in_explorer"})
        for (Rml::Element * button : window.menu())
            if (button->GetInnerRML().contains(application.texts()(item)))
                wrong += std::string(item) + " ";
    const size_t items = window.menu().size();
    const bool is_flagged = window.choose("menu.no_flag");
    report.check("the menu is for the photo under the pointer and has nothing that changes files", items == 7 && wrong.empty() && is_flagged &&
        window.state() == "[a] c | a" && window.marks() == "a4 b0 c2x d0 ", std::format("{} items, {}{}", items, wrong, window.marks()));

    for (int i = 0; i < 4; ++i)
        window.press(SDLK_DELETE);
    report.check("Delete takes the photo out, again and again, and no file is touched", untouched() && window.state() == "c | c" &&
        window.notice() == application.texts()("beside.last_photo") && gallery.shown().size() == 4, window.state());
    window.press(SDLK_ESCAPE);
    report.check("Esc leads back to the gallery with the active photo", window.state() == "closed" && !application.large().isOpen() &&
        window.stem(gallery.current()) == "c" && gallery.selectedCount() == 1 && window.notice().empty(), window.stem(gallery.current()));

    gallery.group({.is_on = true});
    script.settle();
    window.press(SDLK_B);
    const size_t cards = gallery.entries().size();
    window.press(SDLK_SPACE);
    window.press(SDLK_C);
    const std::string start = window.state();
    window.press(SDLK_RIGHT);
    window.press(SDLK_DOWN);
    const std::string next = window.state();
    window.press(SDLK_DOWN);
    const std::string last = window.state();
    window.press(SDLK_UP);
    report.check("one photo of a closed group brings all of it, and Up and Down exchange only the active side", cards == 1 &&
        start == "[a] b | a" && next == "a [c] | c" && last == "a [d] | d" && window.state() == "a [c] | c",
        std::format("{} cards, {}, {}, {}, {}", cards, start, next, last, window.state()));
    window.press(SDLK_DELETE);
    report.check("the next one comes for the one that is taken out", window.state() == "a [d] | d" && untouched(), window.state());
    window.press(SDLK_C);
    report.check("the same key leads back to the large view", window.state() == "closed" && application.large().isOpen() &&
        window.stem(gallery.current()) == "d", window.stem(gallery.current()));
    script.rightClick(script.middleOf(script.find("#large-photo")));
    script.settle();
    const bool is_offered = window.choose("menu.side_by_side");
    report.check("the menu opens it too", is_offered && window.view().isOpen(), window.state());

    window.view().assumeFreeMemory(uint64_t(64) << 20);
    window.press(SDLK_Z);
    script.waitUntil([&] { return window.view().isIdle(); });
    const bool is_small = window.view().picture(0).showsPreview() && !window.view().picture(0).showsRendered() &&
        !window.view().picture(0).sign().empty();
    window.view().assumeFreeMemory(std::nullopt);
    window.press(SDLK_Z);
    window.press(SDLK_Z);
    report.check("with little graphics memory smaller pictures are shown, and a sign says so", is_small &&
        window.view().picture(0).sign().empty(), window.view().picture(0).sign());

    const model::PhotoId edited{gallery.photos()[size_t(gallery.current())].stamp.path};
    const model::EditPatch brighter{{{model::ParamId::exposure, 1.0f}}};
    application.workspace().submit({edited}, [&](core::Command & command) {
        command.finish(command.document().apply(brighter, core::actionOf(brighter), core::Actor::User).transform(
            [](const core::CommitResult &) { return core::CommandResult{true}; }));
    }, [](const auto &) {});
    const ShownPhoto & rendered = window.view().picture(window.view().photos().activePlace());
    const bool is_kept = script.waitUntil([&] { return rendered.showsKept(); });
    if (window.view().view().isFit())
        window.press(SDLK_Z);
    const bool stays_kept = rendered.showsKept();
    window.press(SDLK_Z);
    window.view().assumeFreeMemory(0);
    window.press(SDLK_Z);
    script.waitUntil([&] { return window.view().isIdle(); });
    const bool has_parts = !rendered.showsKept() && rendered.showsRendered();
    window.view().assumeFreeMemory(std::nullopt);
    window.press(SDLK_Z);
    report.check("an edited photo is rendered once for every zoom, and only its visible part with little graphics memory",
        is_kept && stays_kept && has_parts, std::format("{} {} {}", is_kept, stays_kept, has_parts));

    const std::string last_marks = window.marks();
    window.press(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery() && application.isSettled(); });
    report.check("Enter opens the active photo in the editor", !application.isInGallery() && window.state() == "closed" &&
        untouched() && window.marks() == last_marks, window.state());
    window.press(SDLK_G);
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    application.editor().dismissNotice();
    open(root);
    gallery.sort(sorting);
    gallery.group(grouping);
    script.settle();
    fs::remove_all(folder, ignored);
}

void showSideBySide(Application & application, Script & script, const std::string & name, const std::function<void(const std::string &)> & save)
{
    const Beside window(application, script);
    Gallery & gallery = window.gallery();
    gallery.sort({SortBy::Name, false});
    script.goToFirstPhoto();
    window.press(SDLK_C);
    save("beside_notice_" + name);
    application.editor().dismissNotice();
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    save("beside_selection_" + name);
    window.press(SDLK_C);
    save("beside_two_" + name);
    window.press(SDLK_Z);
    save("beside_zoom_" + name);
    window.press(SDLK_Z);
    script.rightClick(window.middle(0));
    save("beside_menu_" + name);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_F2);
    save("beside_off_" + name);
    window.press(SDLK_ESCAPE);
    window.press(SDLK_A, SDL_KMOD_LCTRL);
    window.press(SDLK_C);
    for (size_t i = 0; i < gallery.shown().size(); ++i)
    {
        const LinkedViews & views = window.view().photos().views();
        const auto is_portrait = [&](size_t place) { return views.view(place).photo().height > views.view(place).photo().width; };
        if (is_portrait(0) != is_portrait(1))
            break;
        window.press(SDLK_DOWN);
    }
    save("beside_portrait_" + name);
    window.press(SDLK_Z);
    save("beside_portrait_zoom_" + name);
    window.press(SDLK_ESCAPE);
}

int measureSideBySide(Application & application, Script & script)
{
    const Beside window(application, script);
    script.waitUntil([&] { return !application.gallery().isListing(); }, 60000.0);
    script.settle();
    const auto memory = [&](const char * when) {
        script.runFor(1500);
        const gpu::MemoryState state = gpu::memoryOf(application.graphics().device().info());
        std::printf("Graphics memory %s: %.0f MiB used, %.0f MiB free\n", when, double(state.used) / 1048576.0, double(state.free) / 1048576.0);
    };
    const auto finishFrame = [&] { application.graphics().screen().waitForFrame(); };
    script.goToFirstPhoto();
    memory("before");
    for (int round = 0; round < 3; ++round)
    {
        script.goToFirstPhoto();
        window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
        double start = now();
        script.key(SDLK_C);
        script.waitUntil([&] { return window.view().isOpen() && window.view().isIdle(); });
        finishFrame();
        std::printf("Open until both pictures are there: %.0f ms\n", now() - start);
        script.settle();
        const auto isKept = [&] { return window.view().picture(0).showsKept() && window.view().picture(1).showsKept(); };
        if (window.view().hasRendered() && script.waitUntil(isKept, 5000.0))
            std::printf("Open until both are kept: %.0f ms\n", now() - start);
        memory("with both whole");

        const auto framesUntil = [&](std::vector<double> & times, const std::function<bool()> & done) {
            const int first = application.framesDrawn();
            while (application.framesDrawn() == first || !done())
            {
                const int frames = application.framesDrawn();
                const double begin = now();
                application.step(std::chrono::milliseconds(1));
                finishFrame();
                if (application.framesDrawn() > frames)
                    times.push_back(now() - begin);
            }
        };
        std::vector<double> zoomed, dragged, wheeled;
        start = now();
        script.key(SDLK_Z);
        framesUntil(zoomed, [&] { return application.isSettled(); });
        std::printf("To 100 %% until both are sharp: %.0f ms\n", now() - start);
        print("Frames of it", zoomed);
        memory("at 100 %");
        const model::Point middle = window.middle(0);
        script.press(middle);
        for (int i = 1; i <= 200; ++i)
        {
            const int frames = application.framesDrawn();
            const double begin = now();
            script.move({middle.x + 150.0f * std::sin(float(i) * 0.1f), middle.y + 100.0f * std::cos(float(i) * 0.1f)}, true);
            script.waitUntil([&] { return application.framesDrawn() > frames; }, 1000.0);
            finishFrame();
            dragged.push_back(now() - begin);
        }
        script.release(middle);
        script.settle();
        print("Dragging, each frame", dragged);
        for (int i = 0; i < 16; ++i)
        {
            script.wheel(i % 8 < 4 ? -1.0f : 1.0f, middle);
            framesUntil(wheeled, [&] { return application.isSettled(); });
        }
        print("The wheel, each frame", wheeled);
        window.press(SDLK_ESCAPE);
        memory("after leaving");
    }
    if (application.gallery().shown().size() > SideBySide::PLACES)
    {
        script.goToFirstPhoto();
        window.press(SDLK_A, SDL_KMOD_LCTRL);
        window.press(SDLK_C);
        window.press(SDLK_Z);
        memory("with more photos");
        for (const SDL_Keycode key : {SDLK_DOWN, SDLK_DOWN, SDLK_UP, SDLK_UP})
        {
            const int before = application.gallery().current();
            const double start = now();
            script.key(key);
            script.waitUntil([&] { return application.gallery().current() != before && application.isSettled(); });
            finishFrame();
            std::printf("%s to the next photo at 100 %%: %.0f ms\n", key == SDLK_DOWN ? "Down" : "Up", now() - start);
            script.runFor(1500);
        }
        memory("after the next photos");
        window.press(SDLK_ESCAPE);
    }
    if (window.view().hasRendered())
    {
        script.waitUntil([&] { return !window.view().hasRendered(); }, 150000.0);
        memory("after two minutes in the gallery");
    }
    const int frames = application.framesDrawn();
    script.runFor(5000);
    std::printf("5 s at rest: %d frames\n", application.framesDrawn() - frames);
    return 0;
}
}
