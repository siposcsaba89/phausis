#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <core/file_system.h>
#include <core/picture_tools.h>
#include <rawio/jpeg_files.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

class Jpegs
{
public:
    Jpegs(Application & application, Script & script, const fs::path & folder) :
        m_application(application), m_script(script), m_folder(folder)
    {
    }

    Gallery & gallery() const { return m_application.gallery(); }
    int photo(const char * name) const
    {
        for (const int photo : gallery().shown())
            if (gallery().photos()[size_t(photo)].stamp.path == m_folder / name)
                return photo;
        return -1;
    }
    std::string names() const
    {
        std::string all;
        for (const int photo : gallery().shown())
            all += (all.empty() ? "" : " ") + gallery().photos()[size_t(photo)].name;
        return all;
    }
    std::string notice() const
    {
        const Message notice = m_application.editor().notice();
        return notice ? notice(m_application.texts()) : std::string();
    }
    void select(const char * name) const
    {
        gallery().select(photo(name));
        m_script.settle();
    }
    void open(const char * name) const
    {
        select(name);
        m_script.key(SDLK_RETURN);
        m_script.waitUntil([&] { return !m_application.isInGallery(); });
        m_script.settle();
    }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    bool isVisible(const char * selector) const
    {
        Rml::Element * element = m_script.find(selector);
        return element && element->IsVisible(true);
    }
    /// The largest difference between the window and the pixels of the file, at 100 %.
    int differenceAtFullSize(const char * name) const
    {
        const model::PhotoId photo{m_folder / name};
        model::PhotoSource & source = *m_application.workspace().services().source;
        const model::Image image = core::upright(source.readPreview(photo, 1 << 20).value(), source.readInfo(photo)->orientation);
        const model::Image window = m_application.graphics().screen().readImage();
        const Rml::Vector2f corner = m_script.find("#photo")->GetAbsoluteOffset(Rml::BoxArea::Content).Round();
        const PixelRect place = m_application.view().place({});
        int difference = 0;
        for (int y = 150; y < 350; ++y)
            for (int x = 150; x < 350; ++x)
            {
                const int column = x - int(std::lround(place.x)), row = y - int(std::lround(place.y));
                if (column < 0 || row < 0 || column >= image.size.width || row >= image.size.height)
                    return 255;
                const std::byte * wanted = image.pixels.data() + (size_t(row) * image.size.width + column) * 3;
                const std::byte * shown = window.pixels.data() + ((size_t(corner.y) + y) * window.size.width + size_t(corner.x) + x) * 4;
                for (int c = 0; c < 3; ++c)
                    difference = std::max(difference, std::abs(int(wanted[c]) - int(shown[c])));
            }
        return difference;
    }
private:
    Application & m_application;
    Script & m_script;
    fs::path m_folder;
};

void writeLarge(const fs::path & file)
{
    model::Image image{{8256, 5504}, model::OutputFormat::Rgb8, {}};
    image.pixels.resize(size_t(8256) * 5504 * 3);
    for (size_t i = 0; i < image.pixels.size(); ++i)
        image.pixels[i] = std::byte((i / 3 % 8256 / 9 + i / (3 * 8256) / 7 + i % 3 * 40) % 256);
    static_cast<void>(rawio::JpegFiles().writeJpeg(image, file, {.quality = 90}, model::ExistingFile::Replace));
}

void checkLargeView(Application & application, Script & script, Report & report, const Jpegs & window, const fs::path & folder)
{
    window.open("b.JPG");
    report.check("Enter opens a JPEG in the large view, without controls", application.editor().document() &&
        application.shownPicture() == application.requestedPicture() && window.isVisible(".viewer") &&
        !window.isVisible(".settings") && !window.isVisible("#histogram") && !window.isVisible("#export-button"),
        window.notice());
    window.press(SDLK_1, SDL_KMOD_LCTRL);
    const int difference = window.differenceAtFullSize("b.JPG");
    report.check("at 100 % it shows the pixels of the file", difference <= 1, std::format("difference {}", difference));

    const uint64_t asked = application.requestedPicture();
    const model::Rect before = application.view().region();
    const model::Point middle = script.middleOf(script.find("#photo"));
    script.press(middle);
    script.move({middle.x - 120.0f, middle.y - 60.0f}, true);
    script.release({middle.x - 120.0f, middle.y - 60.0f});
    script.settle();
    const int moved = window.differenceAtFullSize("b.JPG");
    report.check("moving it needs no new picture", application.view().region().x > before.x && moved <= 1 &&
        application.requestedPicture() == asked, std::format("difference {}", moved));
    script.runFor(300);
    const int frames = application.framesDrawn();
    script.runFor(1500);
    report.check("and nothing is drawn while nothing changes", application.framesDrawn() == frames);
    window.press(SDLK_0, SDL_KMOD_LCTRL);

    bool all_refuse = true;
    std::string silent;
    for (const auto & [key, modifiers] : {std::pair(SDLK_W, SDL_KMOD_NONE), {SDLK_C, SDL_KMOD_NONE}, {SDLK_Y, SDL_KMOD_NONE},
             {SDLK_Z, SDL_KMOD_LCTRL}, {SDLK_C, SDL_KMOD_LCTRL}, {SDLK_E, SDL_KMOD_LCTRL}})
    {
        application.editor().dismissNotice();
        window.press(key, modifiers);
        script.waitUntil([&] { return !window.notice().empty(); }, 2000.0);
        if (window.notice().empty() || application.tool() != Tool::None || application.dialogs().isOpen())
        {
            all_refuse = false;
            silent += SDL_GetKeyName(key) + std::string(" ");
        }
    }
    report.check("the keys of the tools only explain why not", all_refuse, silent + window.notice());
    application.editor().dismissNotice();
    window.press(SDLK_4);
    script.waitUntil([&] { return fs::exists(folder / "b.JPG.pixellight.json"); });
    report.check("stars are saved beside it", application.editor().document()->mark().rating == 4 &&
        fs::exists(folder / "b.JPG.pixellight.json") && !application.editor().document()->isEdited());

    window.press(SDLK_LEFT);
    const bool raw = application.editor().document()->photo().path.filename() == "a.CR2" && window.isVisible(".settings") &&
        application.shownPicture() == application.requestedPicture();
    window.press(SDLK_RIGHT);
    report.check("the arrow keys go to a raw photo and back", raw &&
        application.editor().document()->photo().path.filename() == "b.JPG" && window.isVisible(".viewer"));
}

void checkLargeFiles(Application & application, Script & script, Report & report, const Jpegs & window)
{
    window.press(SDLK_G);
    window.select("large.JPG");
    const auto start = std::chrono::steady_clock::now();
    double longest = 0.0;
    script.key(SDLK_RETURN);
    const auto milliseconds = [](auto time) { return std::chrono::duration<double, std::milli>(time).count(); };
    while (!application.isSettled() || application.isInGallery())
    {
        const auto step = std::chrono::steady_clock::now();
        if (milliseconds(step - start) > 20000.0)
            break;
        application.step(std::chrono::milliseconds(5));
        longest = std::max(longest, milliseconds(std::chrono::steady_clock::now() - step));
    }
    const double all = milliseconds(std::chrono::steady_clock::now() - start);
    window.press(SDLK_1, SDL_KMOD_LCTRL);
    const int difference = window.differenceAtFullSize("large.JPG");
    report.check("a JPEG of 45 megapixels does not block the window", longest < 100.0 && difference <= 1,
        std::format("ready after {:.0f} ms, longest step {:.0f} ms, difference {}", all, longest, difference));
    window.press(SDLK_G);
    window.open("damaged.JPG");
    report.check("a damaged one is explained", !window.notice().empty(), window.notice());
    application.editor().dismissNotice();
    if (!application.isInGallery())
        window.press(SDLK_G);
}

void checkGroups(Application & application, Script & script, Report & report, const Jpegs & window, const fs::path & folder)
{
    window.open("a.CR2");
    application.editor().set(model::ParamId::exposure, 1.0f);
    script.settle();
    window.press(SDLK_C, SDL_KMOD_LCTRL);
    window.press(SDLK_G);
    window.select("pair.CR2");
    window.gallery().toggle(window.photo("b.JPG"));
    window.gallery().toggle(window.photo("c.JPG"));
    script.settle();
    application.editor().dismissNotice();
    window.press(SDLK_V, SDL_KMOD_LCTRL);
    script.waitUntil([&] { return fs::exists(folder / "pair.CR2.pixellight.json") && !window.notice().empty(); });
    report.check("pasting settings changes the raw photo and leaves out the JPEGs",
        window.gallery().photos()[size_t(window.photo("pair.CR2"))].is_edited && !fs::exists(folder / "c.JPG.pixellight.json") &&
        !window.gallery().photos()[size_t(window.photo("b.JPG"))].is_edited, window.notice());
    application.editor().dismissNotice();
    window.press(SDLK_E, SDL_KMOD_LCTRL);
    Rml::Element * title = application.dialogs().document().QuerySelector(".dialog-title");
    report.check("the export takes only the raw photo", application.dialogs().isDialog(), title ? title->GetInnerRML() : "");
    window.press(SDLK_ESCAPE);
    window.gallery().select(window.photo("c.JPG"));
    window.press(SDLK_E, SDL_KMOD_LCTRL);
    report.check("and explains when there is none", !application.dialogs().isOpen() && !window.notice().empty(), window.notice());
    application.editor().dismissNotice();

    core::PhotoFilter filter;
    filter.is_jpeg = false;
    window.gallery().filter(filter);
    script.settle();
    report.check("the filter hides the JPEGs and they are counted", window.names() == "a.CR2 pair.CR2" &&
        window.gallery().hiddenJpegs() == 4 && window.isVisible(".jpegs span"), window.names());
    filter.is_jpeg = true;
    window.gallery().filter(filter);
    script.settle();
    report.check("or shows only them", window.names() == "b.JPG c.JPG damaged.JPG large.JPG", window.names());
    window.gallery().filter({});
    script.settle();
}

void checkFileFunctions(Application & application, Script & script, Report & report, const Jpegs & window, const fs::path & folder)
{
    Dialogs & dialogs = application.dialogs();
    const auto rename = [&](const char * name) {
        window.press(SDLK_F2);
        script.type(name);
        window.press(SDLK_RETURN);
    };
    window.select("c.JPG");
    rename("a");
    script.waitUntil([&] { return dialogs.document().QuerySelector(".dialog-problem") != nullptr &&
        dialogs.document().QuerySelector(".dialog-problem")->IsVisible(true); }, 3000.0);
    report.check("a JPEG does not get the name of a raw photo", dialogs.isOpen() && fs::exists(folder / "c.JPG") &&
        !fs::exists(folder / "a.JPG"), dialogs.document().QuerySelector(".dialog-problem")->GetInnerRML());
    window.press(SDLK_ESCAPE);
    window.select("b.JPG");
    rename("d");
    report.check("another name is fine, and its stars go along", script.waitUntil([&] {
        return fs::exists(folder / "d.JPG") && fs::exists(folder / "d.JPG.pixellight.json") && window.photo("d.JPG") >= 0;
    }) && !fs::exists(folder / "b.JPG") && !fs::exists(folder / "b.JPG.pixellight.json") &&
        window.gallery().photos()[size_t(window.photo("d.JPG"))].mark.rating == 4, window.notice());

    fs::copy_file(folder / "a.CR2", folder / "d.CR2");
    const bool paired = script.waitUntil([&] { return window.photo("d.CR2") >= 0 && window.photo("d.JPG") < 0; });
    const bool has_mark = paired && window.gallery().photos()[size_t(window.photo("d.CR2"))].has_jpeg;
    script.settle();
    fs::remove(folder / "d.CR2");
    report.check("a raw photo with its name takes the JPEG, until it is gone again", has_mark && script.waitUntil([&] {
        return window.photo("d.CR2") < 0 && window.photo("d.JPG") >= 0;
    }) && window.gallery().photos()[size_t(window.photo("d.JPG"))].mark.rating == 4, window.names());
}
}

void checkJpegPhotos(Application & application, Script & script, Report & report)
{
    const fs::path root = *application.gallery().folder();
    const fs::path pairs = root / "pairs", folder = root / "jpeg check";
    std::error_code ignored;
    if (!fs::exists(pairs / "lone_1.JPG"))
        return;
    fs::remove_all(folder, ignored);
    fs::create_directories(folder);
    fs::copy_file(pairs / "IMG_7405.CR2", folder / "a.CR2");
    fs::copy_file(pairs / "lone_1.JPG", folder / "b.JPG");
    fs::copy_file(pairs / "lone_2.JPG", folder / "c.JPG");
    fs::copy_file(pairs / "IMG_7619.CR2", folder / "pair.CR2");
    fs::copy_file(pairs / "lone_1.JPG", folder / "pair.JPG");
    std::ofstream(folder / "damaged.JPG") << "no picture";
    writeLarge(folder / "large.JPG");

    const PhotoSort old_order = application.gallery().sorting();
    application.gallery().sort({SortBy::Name, false});
    application.open(folder);
    script.waitUntil([&] {
        return application.gallery().folder() && isSamePath(*application.gallery().folder(), folder) &&
            !application.gallery().isListing();
    });
    application.drawToImage(model::Size{1600, 900});
    script.settle();
    const Jpegs window(application, script, folder);
    Rml::ElementList marks;
    script.find("#gallery")->QuerySelectorAll(marks, ".only-jpeg");
    const auto marked = std::ranges::count_if(marks, [](Rml::Element * mark) { return mark->IsVisible(true); });
    report.check("JPEGs without a raw photo are tiles with a mark, between the others", marked == 4 &&
        window.names() == "a.CR2 b.JPG c.JPG damaged.JPG large.JPG pair.CR2" && window.gallery().hiddenJpegs() == 0,
        std::format("{} marks, {}", marked, window.names()));
    application.explorer().toggleInfo();
    window.select("b.JPG");
    script.runFor(400);
    script.settle();
    report.check("the data panel shows what is known", window.isVisible("#info .states") && window.isVisible("#info .info-row"));
    application.explorer().toggleInfo();
    checkLargeView(application, script, report, window, folder);
    checkLargeFiles(application, script, report, window);
    checkGroups(application, script, report, window, folder);
    checkFileFunctions(application, script, report, window, folder);

    application.drawToImage(std::nullopt);
    application.editor().dismissNotice();
    application.gallery().sort(old_order);
    application.open(root);
    script.waitUntil([&] { return isSamePath(*application.gallery().folder(), root) && !application.gallery().isListing(); });
    script.settle();
    fs::remove_all(folder, ignored);
}

void showJpeg(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    const std::vector<int> & shown = application.gallery().shown();
    const auto jpeg = std::ranges::find_if(shown, [&](int photo) { return application.gallery().photos()[size_t(photo)].isJpeg(); });
    if (jpeg == shown.end())
        return;
    application.gallery().select(*jpeg);
    const bool was_shown = application.explorer().settings().info_shown;
    if (!was_shown)
        application.explorer().toggleInfo();
    script.runFor(400);
    save("jpeg_info_" + name);
    if (!was_shown)
        application.explorer().toggleInfo();
    script.settle();
    script.rightClick(script.middleOf(application.ui().gallery().elementOf(application.gallery().current())));
    save("jpeg_menu_" + name);
    script.key(SDLK_ESCAPE);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.runFor(400);
    save("jpeg_opened_" + name);
    script.key(SDLK_W);
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    save("jpeg_full_" + name);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    application.editor().dismissNotice();
    script.key(SDLK_G);
    script.settle();
    application.gallery().selectAll();
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    save("jpeg_export_" + name);
    script.key(SDLK_ESCAPE);
    script.key(SDLK_HOME);
    script.settle();
}
}
