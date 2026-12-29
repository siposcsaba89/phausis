#include "dev/script.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <fstream>
#include <regex>
#include <thread>
#include "dev/report.h"
#include "simulated_camera.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;
using std::chrono::local_seconds;

const local_seconds DAY = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + std::chrono::hours(12);

class ImportWindow
{
public:
    ImportWindow(Application & application, Script & script) : m_application(application), m_script(script) {}

    Rml::Element * find(const std::string & selector) const
    {
        return m_application.dialogs().document().QuerySelector(selector);
    }
    std::string text(const std::string & selector) const
    {
        Rml::Element * element = find(selector);
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    }
    std::string note(int field) const { return text(std::format(".setting[field=\"{}\"] .setting-note", field)); }
    std::string chosen() const { return text(".dialog-row .dialog-value"); }
    bool isAsking() const { return m_application.dialogs().isDialog() && find(".setting"); }
    bool canImport() const
    {
        Rml::Element * button = find(".dialog-buttons .default");
        return button && !button->IsClassSet("off");
    }
    void click(const std::string & selector)
    {
        m_script.click(m_script.middleOf(find(selector)));
        m_script.settle();
    }
    std::vector<Rml::Element *> tiles() const
    {
        Rml::ElementList found;
        m_application.dialogs().document().QuerySelectorAll(found, "#tiles .tile");
        std::erase_if(found, [](Rml::Element * tile) { return !tile->IsVisible(true); });
        std::ranges::sort(found, {}, [](Rml::Element * tile) { return std::pair(tile->GetAbsoluteTop(), tile->GetAbsoluteLeft()); });
        return found;
    }
    bool waitForPictures()
    {
        m_script.settle();
        const bool loaded = m_script.waitUntil([&] { return m_application.dialogs().missingPictures() == 0; });
        m_script.settle();
        return loaded;
    }
    void clickButton(int number)
    {
        click(std::format(".dialog-buttons > div:nth-child({}) button", number));
    }
    bool waitForList()
    {
        const bool ready = m_script.waitUntil([&] { return m_application.importing().isReady(); });
        m_script.settle();
        return ready;
    }
    bool waitForEnd()
    {
        const bool ended = m_script.waitUntil([&] {
            return m_application.dialogs().isDialog() && !find(".setting") && !m_application.workspace().jobs().isRunning(
                core::JobKind::Import) && text(".dialog-title") != m_application.texts()("progress.importing");
        }, 60000.0);
        m_script.settle();
        return ended;
    }
private:
    Application & m_application;
    Script & m_script;
};

SimulatedPlaces & placesOf(Application & application)
{
    return dynamic_cast<SimulatedPlaces &>(*application.workspace().services().places);
}

void addPhoto(SimulatedCamera & camera, const std::string & name, const fs::path & photo, local_seconds time)
{
    const fs::path path = fs::path("SD/DCIM/100CANON") / name;
    camera.add(path, {}, time);
    camera.objects.at(path.generic_string()).size = fs::file_size(photo);
    camera.contents.erase(path.generic_string());
    camera.on_disk[path.generic_string()] = photo;
}

/// The one that the camera has stored in a CR2 file.
std::string thumbnailIn(const fs::path & photo)
{
    std::string start(size_t(200) << 10, '\0');
    std::ifstream(photo, std::ios::binary).read(start.data(), std::streamsize(start.size()));
    const size_t first = start.find("\xFF\xD8\xFF\xDB"), last = start.find("\xFF\xD9", first);
    return first == start.npos || last == start.npos ? std::string() : start.substr(first, last + 2 - first);
}

size_t photosIn(const fs::path & folder)
{
    return size_t(std::ranges::count_if(fs::recursive_directory_iterator(folder), [](const fs::directory_entry & entry) {
        return entry.is_regular_file() && entry.path().extension() == ".CR2";
    }));
}
}

void checkImportPhotos(Application & application, Script & script, Report & report, const std::vector<fs::path> & sources,
    const fs::path & target)
{
    ImportWindow window(application, script);
    SimulatedPlaces & places = placesOf(application);
    const size_t before = photosIn(target);
    const auto number = std::chrono::system_clock::now().time_since_epoch() / std::chrono::seconds(1) % 100'000'000;
    const auto camera = std::make_shared<SimulatedCamera>();
    camera->thumbnail_of = thumbnailIn;
    camera->thumbnail_time = std::chrono::milliseconds(10);
    const int MANY = 3000;
    for (int i = 0; i < MANY + 4; ++i)
    {
        const auto time = i < MANY ? DAY + std::chrono::days(20) + std::chrono::seconds(i) : DAY + std::chrono::days(21) + std::chrono::seconds(i);
        const std::string name = std::format("IMP_{}_{:04}", number, i);
        addPhoto(*camera, name + ".CR2", sources[size_t(i) % sources.size()], time);
        if (i >= MANY)
            camera->add(fs::path("SD/DCIM/100CANON") / (name + ".JPG"), thumbnailIn(sources.front()), time);
    }
    places.connect("Canon EOS 77D", camera);
    script.waitUntil([&] { return script.find("#import-button")->IsClassSet("found"); });
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    window.click("#list > div:nth-child(3) .old");
    const bool loaded = window.waitForPictures();
    report.check("a day opens and shows a raw file and its JPEG as one picture", loaded && window.tiles().size() == 4 &&
        camera->thumbnails().size() == 4 && window.text("#tiles .marked .tile-mark") == application.texts()("gallery.raw_jpeg"),
        std::format("{} tiles, {} read", window.tiles().size(), camera->thumbnails().size()));

    const std::string all = window.chosen();
    script.click(script.middleOf(window.tiles().front()));
    script.settle();
    const std::string without_one = window.chosen();
    const bool is_partly = window.find("#list > div:nth-child(3) .list-row")->IsClassSet("partly");
    window.click("#list > div:nth-child(3) .check-area");
    const std::string again = window.chosen();
    window.click("#list > div:nth-child(3) .check-area");
    const std::string none = window.chosen();
    report.check("a single photo is left out, and the check of the day takes all or none", all.starts_with("3,008 ") &&
        without_one.starts_with("3,006 ") && is_partly && again == all && none.starts_with("3,000 "),
        std::format("{}; {}; {}; {}", all, without_one, again, none));

    window.click("#list > div:nth-child(4) .old");
    window.waitForPictures();
    const model::Point middle = script.middleOf(window.find("#list"));
    size_t most_tiles = 0;
    double longest = 0.0;
    for (int i = 0; i < 40; ++i)
    {
        script.wheel(-12, middle);
        const auto start = std::chrono::steady_clock::now();
        script.runFor(5);
        longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        most_tiles = std::max(most_tiles, window.tiles().size());
    }
    const bool settled = window.waitForPictures();
    const size_t read = camera->thumbnails().size();
    report.check("a day with 3,000 photos has few elements, and reads only what is seen", settled && most_tiles < 80 && read < 1000 &&
        window.find("#list")->GetScrollTop() > 3000.0f, std::format("{} tiles, {} read, {:.0f} ms, at {:.0f}", most_tiles, read, longest,
            window.find("#list")->GetScrollTop()));
    script.key(SDLK_PAGEUP);
    script.wheel(1000, middle);
    script.runFor(500);
    window.waitForPictures();
    window.click("#list > div:nth-child(4) .check-area");
    window.click("#list > div:nth-child(4) .old");
    script.click(script.middleOf(window.tiles().at(1)));
    script.settle();
    window.click("#list > div:nth-child(4) .old");
    script.wheel(-12, middle);
    script.settle();
    const size_t before_copy = camera->thumbnails().size();
    application.importing().useFolder(target);
    window.waitForList();
    script.key(SDLK_RETURN);
    const bool has_ended = window.waitForEnd();
    script.settle();
    report.check("only the photo that is chosen is copied, and no picture is read meanwhile", has_ended && photosIn(target) == before + 1 &&
        camera->thumbnails().size() <= before_copy + 20 && window.text(".dialog-title") == application.texts()("import.done"),
        std::format("{} photos, {} read", photosIn(target) - before, camera->thumbnails().size() - before_copy));
    script.key(SDLK_RETURN);
    script.settle();

    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    window.click("#list > div:nth-child(3) .old");
    window.waitForPictures();
    report.check("an imported photo is marked and has no check", window.tiles().size() == 4 && window.tiles()[1]->IsClassSet("noted") &&
        !window.tiles()[0]->IsClassSet("noted"));
    application.dialogs().close();
    script.settle();

    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    camera->hangs = true;
    window.click("#list > div:nth-child(3) .old");
    script.runFor(100);
    script.key(SDLK_RETURN);
    const auto start = std::chrono::steady_clock::now();
    script.runFor(50);
    const bool is_alive = std::chrono::steady_clock::now() - start < std::chrono::seconds(1);
    // The simulated camera ends the call when it is told to.
    script.waitUntil([&] { return camera->cancelled > 0; }, 5000.0);
    script.runFor(100);
    script.key(SDLK_ESCAPE);
    script.runFor(100);
    report.check("a camera that hangs while it sends a picture does not hold the window", is_alive && camera->cancelled > 0,
        std::format("{} cancels", camera->cancelled.load()));
    camera->hangs = false;
    script.waitUntil([&] { return !application.workspace().jobs().isRunning(core::JobKind::Import); });
    script.settle();
    application.dialogs().close();
    places.disconnect("Canon EOS 77D");
    script.settle();

    script.key(SDLK_I, SDL_KMOD_LCTRL);
    script.settle();
    application.importing().useSource(sources.front().parent_path());
    window.waitForList();
    for (const int row : {5, 4, 3})
        window.click(std::format("#list > div:nth-child({}) .old", row));
    window.waitForPictures();
    const std::vector<Rml::Element *> tiles = window.tiles();
    report.check("the pictures of a folder are shown", !tiles.empty() &&
        std::ranges::any_of(tiles, [](Rml::Element * tile) { return !tile->IsClassSet("empty"); }), std::format("{} tiles", tiles.size()));
    script.key(SDLK_ESCAPE);
    script.settle();
}

std::string takenOn(std::string photo, local_seconds time)
{
    const std::string_view start = std::string_view(photo).substr(0, size_t(64) << 10);
    std::match_results<std::string_view::const_iterator> found;
    if (!std::regex_search(start.begin(), start.end(), found, std::regex(R"(\d{4}:\d\d:\d\d \d\d:\d\d:\d\d)")))
        return photo;
    const std::string old = found.str().substr(0, 10), day = std::format("{:%Y:%m:%d}", std::chrono::floor<std::chrono::days>(time));
    for (size_t place = photo.find(old); place != photo.npos; place = photo.find(old, place + day.size()))
        photo.replace(place, day.size(), day);
    return photo;
}

void checkDays(Application & application, Script & script, Report & report, const fs::path & photo, int64_t number)
{
    std::ifstream file(photo, std::ios::binary);
    const std::string content(std::istreambuf_iterator<char>(file), {});
    ImportWindow window(application, script);
    const Gallery & gallery = application.gallery();
    const auto import = [&](int first, int days) {
        const auto camera = std::make_shared<SimulatedCamera>();
        for (int i = 0; i < 2; ++i)
        {
            const local_seconds time = DAY + std::chrono::days(first + i * days);
            camera->add(fs::path("SD/DCIM/100CANON") / std::format("IMG_{}_{}.CR2", number, first + i), takenOn(content, time), time);
        }
        application.editor().dismissNotice();
        placesOf(application).connect("Camera", camera);
        script.waitUntil([&] { return script.find("#import-button")->IsClassSet("found"); });
        script.key(SDLK_I, SDL_KMOD_LCTRL);
        window.waitForList();
        script.key(SDLK_RETURN);
        window.waitForEnd();
        script.waitUntil([&] { return !gallery.isListing(); });
        placesOf(application).disconnect("Camera");
        script.key(SDLK_RETURN);
        script.settle();
        const Message notice = application.editor().notice();
        return notice ? notice(application.texts()) : std::string();
    };
    const std::string no_notice = import(10, 1);
    report.check("the photos of several days are shown together", no_notice.empty() && gallery.photos().size() == 2 && gallery.selectedCount() == 1 &&
        gallery.hasSubfolders() && gallery.isOnlyHere() && !application.explorer().settings().include_subfolders,
        std::format("{} of {} selected in {}", gallery.selectedCount(), gallery.photos().size(), core::toUtf8(gallery.folder()->filename())));
    const std::string notice = import(20, 400);
    report.check("of days in several years the last one is shown, and a notice names the other", !notice.empty() &&
        gallery.selectedCount() == 1 && !gallery.hasSubfolders(), notice);
    application.editor().dismissNotice();
}

void checkImport(Application & application, Script & script, Report & report)
{
    ImportWindow window(application, script);
    SimulatedPlaces & places = placesOf(application);
    const Texts & texts = application.texts();
    const fs::path root = *application.gallery().folder();
    const fs::path target = root / "import check";
    std::error_code ignored;
    fs::remove_all(target, ignored);
    fs::create_directories(target);
    std::vector<fs::path> sources;
    for (const GalleryPhoto & photo : application.gallery().photos())
        if (photo.stamp.size > 1'000'000 && !photo.is_gone && sources.size() < 3)
            sources.push_back(photo.stamp.path);
    // The list of imported photos stays from one check to the next, so the names are new ones.
    const auto number = std::chrono::system_clock::now().time_since_epoch() / std::chrono::seconds(1) % 100'000'000;
    const auto name = [&](int photo) { return std::format("IMG_{}_{}.CR2", number, photo); };

    SDL_SetWindowSize(application.window(), 1100, 700);
    SDL_SyncWindow(application.window());
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+I opens the import, and without a camera it says what to do", window.isAsking() &&
        window.note(0) == texts("import.no_source_note") && !window.canImport());
    script.key(SDLK_ESCAPE);
    script.settle();

    const auto camera = std::make_shared<SimulatedCamera>();
    for (int i = 0; i < 3; ++i)
        addPhoto(*camera, name(i), sources[size_t(i) % sources.size()], DAY + std::chrono::days(i));
    camera->describe_time = std::chrono::milliseconds(30);
    places.connect("Canon EOS 77D", camera);
    const bool is_found = script.waitUntil([&] { return script.find("#import-button")->IsClassSet("found"); });
    script.settle();
    report.check("a connected camera is only shown on the button", is_found && !application.dialogs().isOpen() &&
        camera->opened == 0);

    script.click(script.middleOf(script.find("#import-button")));
    const bool has_list = window.waitForList();
    report.check("the new photos of the camera are listed by day", has_list && window.chosen().starts_with("3 ") &&
        !window.canImport(), window.chosen());
    application.importing().useFolder(target);
    window.waitForList();
    window.click("#list > div:nth-child(3) .check-area");
    const std::string two = window.chosen();
    window.click("#list > div:nth-child(2) .check-area");
    report.check("a day can be left out", two.starts_with("2 ") && window.chosen().starts_with("3 ") && window.canImport(), two);

    window.clickButton(1);
    window.waitForList();
    const std::string marked = window.chosen();
    report.check("marked photos are not new any more", marked == "0", marked);
    Rml::ElementList buttons;
    application.dialogs().document().QuerySelectorAll(buttons, ".setting button.tool");
    for (Rml::Element * button : buttons)
        if (button->IsVisible(true) && button->GetInnerRML() == texts("import.take_back"))
        {
            script.click(script.middleOf(button));
            break;
        }
    script.waitUntil([&] { return window.chosen().starts_with("3 "); }, 3000.0);
    window.waitForList();
    report.check("and the mark can be taken back", window.chosen().starts_with("3 ") && window.canImport(), window.chosen());

    const int frames = application.framesDrawn();
    script.runFor(1000);
    report.check("the open import dialog draws nothing", application.framesDrawn() == frames);
    script.key(SDLK_RETURN);
    const bool has_ended = window.waitForEnd();
    script.settle();
    report.check("the photos are copied, and the gallery opens them", has_ended && photosIn(target) == 3 &&
        window.text(".dialog-title") == texts("import.done") && !isSamePath(*application.gallery().folder(), root) &&
        application.gallery().selectedCount() == 1, std::format("{} files, {} selected in {}", photosIn(target),
            application.gallery().selectedCount(), core::toUtf8(application.gallery().folder()->filename())));
    script.key(SDLK_RETURN);
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    report.check("afterwards nothing is new", window.note(0) == texts("import.all_known") && !window.canImport(), window.chosen());
    script.key(SDLK_ESCAPE);
    script.settle();

    for (const fs::directory_entry & entry : fs::recursive_directory_iterator(target))
        if (entry.is_regular_file())
        {
            fs::remove(entry.path());
            break;
        }
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    const std::string offered = window.note(6);
    const bool offers = !offered.empty() && !window.canImport();
    window.click(".setting[field=\"6\"] .switch");
    window.waitForList();
    const std::string unticked = window.chosen();
    const bool has_no_tick = unticked == "0" && !window.canImport();
    window.click(".list-row .check-area");
    const std::string lost = window.chosen();
    script.key(SDLK_RETURN);
    window.waitForEnd();
    report.check("a photo that was lost can be imported again", offers && has_no_tick && photosIn(target) == 3,
        std::format("{} '{}' {} '{}' '{}' {}", offers, offered, has_no_tick, unticked, lost, photosIn(target)));
    script.key(SDLK_RETURN);
    script.settle();

    for (int i = 3; i < 6; ++i)
        addPhoto(*camera, name(i), sources[size_t(i) % sources.size()], DAY + std::chrono::days(i));
    camera->before_read = [&, first = std::string()](const std::string & file, size_t) mutable {
        if (first.empty())
            first = file;
        if (file != first)
            camera->is_pulled = true;
    };
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    script.key(SDLK_RETURN);
    window.waitForEnd();
    report.check("a pulled cable is explained with the missing files, and the finished ones stay", photosIn(target) == 4 &&
        window.text(".dialog-title") == texts("import.incomplete") && !window.text(".list-row .old").empty(),
        window.text(".list-row .old") + ": " + window.text(".list-row .new"));
    places.disconnect("Canon EOS 77D");
    const auto again = std::make_shared<SimulatedCamera>();
    again->objects = camera->objects;
    again->on_disk = camera->on_disk;
    places.connect("Canon EOS 77D", again);
    script.runFor(100);
    window.clickButton(2);
    window.waitForList();
    const std::string rest = window.chosen();
    script.key(SDLK_RETURN);
    window.waitForEnd();
    report.check("after connecting it again the import goes on", rest.starts_with("2 ") && photosIn(target) == 6, rest);
    script.key(SDLK_RETURN);
    script.settle();

    application.open(root);
    script.waitUntil([&] { return isSamePath(*application.gallery().folder(), root); });
    addPhoto(*again, name(6), sources.front(), DAY + std::chrono::days(6));
    std::atomic<bool> goes_on = false;
    again->before_read = [&](const std::string &, size_t) {
        while (!goes_on)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
    };
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    window.waitForList();
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return window.text(".dialog-title") == texts("progress.importing"); }, 5000.0);
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool is_hidden = !application.dialogs().isOpen() && application.workspace().jobs().isRunning(core::JobKind::Import);
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    script.settle();
    const bool is_back = window.text(".dialog-title") == texts("progress.importing");
    window.clickButton(1);
    goes_on = true;
    script.waitUntil([&] { return !application.workspace().jobs().isRunning(core::JobKind::Import); });
    script.settle();
    report.check("an import goes on in the background and does not interrupt at its end", is_hidden && is_back && photosIn(target) == 7 &&
        !application.dialogs().isOpen() && isSamePath(*application.gallery().folder(), root) && script.find("#import-notice")->IsVisible(true),
        std::format("{} {} {}", is_hidden, is_back,
            photosIn(target)));
    report.check("its message waits until somebody is there",
        script.waitUntil([&] { return !application.importing().nextDeadline(); }, 4000.0) && script.find("#import-notice")->IsVisible(true));
    script.key(SDLK_RIGHT);
    script.settle();
    report.check("and goes away some time later", application.importing().nextDeadline().has_value());
    script.click(script.middleOf(script.find("#import-button")));
    script.settle();
    report.check("the button leads to the photos then", !application.dialogs().isOpen() && !isSamePath(*application.gallery().folder(), root) &&
        !script.find("#import-notice")->IsVisible(true));
    again->before_read = nullptr;

    places.disconnect("Canon EOS 77D");
    checkDays(application, script, report, sources.front(), number);
    places.connect("Canon EOS 77D", again);
    again->hangs = true;
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    script.runFor(300);
    const auto start = std::chrono::steady_clock::now();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("a camera that hangs does not hold the window", !application.dialogs().isOpen() &&
        std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
    script.waitUntil([&] { return again->cancelled > 0; }, 3000.0);
    again->hangs = false;
    places.disconnect("Canon EOS 77D");
    script.waitUntil([&] { return !script.find("#import-button")->IsClassSet("found"); });
    checkImportPhotos(application, script, report, sources, target);
    application.open(root);
    script.waitUntil([&] { return isSamePath(*application.gallery().folder(), root); });
    script.settle();
    fs::remove_all(target, ignored);
}

void showImport(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    ImportWindow window(application, script);
    SimulatedPlaces & places = placesOf(application);
    const fs::path root = *application.gallery().folder();
    const fs::path imported = root / "import";
    fs::create_directories(imported);
    std::vector<fs::path> sources;
    script.waitUntil([&] {
        for (const GalleryPhoto & photo : application.gallery().photos())
            if (photo.stamp.size > 1'000'000 && fs::exists(photo.stamp.path) && !thumbnailIn(photo.stamp.path).empty())
                sources.push_back(photo.stamp.path);
        return !sources.empty();
    });
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    save("import_none_" + name);
    script.key(SDLK_ESCAPE);
    const auto camera = std::make_shared<SimulatedCamera>();
    for (int day = 0; day < 14; ++day)
        for (int i = 0; i < 12 + day * 7 % 40; ++i)
        {
            const fs::path file = fs::path("SD/DCIM/100CANON") / std::format("IMG_{:04}", day * 100 + i);
            const auto time = DAY + std::chrono::days(day * 5) + std::chrono::minutes(i);
            addPhoto(*camera, file.filename().concat(".CR2").string(), sources[size_t(i) % sources.size()], time);
            addPhoto(*camera, file.filename().concat(".JPG").string(), sources.front(), time);
        }
    camera->thumbnail_of = thumbnailIn;
    camera->add("SD/DCIM/100CANON/MVI_0900.MP4", {}, DAY);
    camera->objects.at("SD/DCIM/100CANON/MVI_0900.MP4").size = 380'000'000;
    camera->add("SD/MISC/SETTINGS.CSD", "x", DAY);
    places.connect("Canon EOS 77D", camera);
    script.waitUntil([&] { return script.find("#import-button")->IsClassSet("found"); });
    script.settle();
    script.move(script.middleOf(script.find("#import-button")));
    script.runFor(900);
    save("import_button_" + name);
    camera->describe_time = std::chrono::milliseconds(4);
    script.key(SDLK_I, SDL_KMOD_LCTRL);
    script.runFor(1200);
    save("import_listing_" + name);
    window.waitForList();
    application.importing().useFolder(imported);
    window.waitForList();
    window.click("#list > div:nth-child(4) .check-area");
    save("import_" + name);
    window.click("#list > div:nth-child(3) .old");
    window.waitForPictures();
    script.click(script.middleOf(window.tiles().at(1)));
    script.click(script.middleOf(window.tiles().at(4)));
    script.move(script.middleOf(window.tiles().at(2)));
    window.waitForPictures();
    save("import_photos_" + name);
    script.wheel(-5, script.middleOf(window.find("#list")));
    script.runFor(600);
    window.waitForPictures();
    save("import_photos_scrolled_" + name);
    script.wheel(100, script.middleOf(window.find("#list")));
    script.runFor(600);
    window.click("#list > div:nth-child(3) .old");
    window.click(".setting[field=\"0\"] .opener");
    save("import_sources_" + name);
    script.key(SDLK_ESCAPE);
    script.settle();
    window.clickButton(1);
    window.waitForList();
    save("import_marked_" + name);
    window.click("#list > div:nth-child(3) .old");
    window.waitForPictures();
    save("import_photos_marked_" + name);
    Rml::ElementList buttons;
    application.dialogs().document().QuerySelectorAll(buttons, ".setting button.tool");
    for (Rml::Element * button : buttons)
        if (button->IsVisible(true) && button->GetInnerRML() == application.texts()("import.take_back"))
        {
            script.click(script.middleOf(button));
            break;
        }
    window.waitForList();
    script.waitUntil([&] { return window.canImport(); });
    script.settle();
    camera->before_read = [&](const std::string & file, size_t) { camera->is_pulled = camera->is_pulled || file.ends_with("0003.CR2"); };
    camera->read_time = std::chrono::milliseconds(3);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return photosIn(imported) > 1; });
    save("import_progress_" + name);
    window.waitForEnd();
    save("import_problems_" + name);
    script.key(SDLK_RETURN);
    places.disconnect("Canon EOS 77D");
    script.waitUntil([&] { return !script.find("#import-button")->IsClassSet("found"); });
    application.open(root);
    script.waitUntil([&] { return isSamePath(*application.gallery().folder(), root); });
    script.settle();
    std::error_code ignored;
    fs::remove_all(imported, ignored);
}
}
