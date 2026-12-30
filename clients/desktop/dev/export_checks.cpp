#include "dev/script.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <common/settings.h>
#include <dev/picture_files.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr const char * QUALITY = ".setting[field=\"3\"] .number";

class ExportWindow
{
public:
    ExportWindow(Application & application, Script & script) : m_application(application), m_script(script) {}

    Rml::Element * find(const std::string & selector) const
    {
        return m_application.dialogs().document().QuerySelector(selector);
    }
    std::string text(const std::string & selector) const
    {
        Rml::Element * element = find(selector);
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    }
    std::string choice(int field) const { return text(std::format(".setting[field=\"{}\"] .chosen", field)); }
    std::string note(int field) const { return text(std::format(".setting[field=\"{}\"] .setting-note", field)); }
    bool isAsking() const { return m_application.dialogs().isDialog() && find(".setting"); }
    void click(const std::string & selector)
    {
        m_script.click(m_script.middleOf(find(selector)));
        m_script.settle();
    }
    void choose(int field, int item)
    {
        click(std::format(".setting[field=\"{}\"] .opener", field));
        click(std::format("#menu > div:nth-child({}) button", item));
    }
    /// Starts the export and waits for the result.
    bool run()
    {
        m_script.key(SDLK_RETURN);
        const bool ended = m_script.waitUntil([&] {
            return m_application.dialogs().isDialog() && !find(".setting") &&
                text(".dialog-title") != m_application.texts()("progress.exporting");
        }, 30000.0);
        m_script.settle();
        return ended;
    }
private:
    Application & m_application;
    Script & m_script;
};

model::Size sizeOf(const fs::path & jpeg)
{
    std::ifstream file(jpeg, std::ios::binary);
    std::vector<char> data(std::istreambuf_iterator<char>(file), {});
    const auto image = pictureFiles().decodeJpeg(std::as_bytes(std::span(data)));
    return image ? image->size : model::Size();
}

std::string contentOf(const fs::path & path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
}

void checkExport(Application & application, Script & script, Report & report, const fs::path & photo)
{
    Editor & editor = application.editor();
    ExportWindow window(application, script);
    const fs::path folder = photo.parent_path();
    const fs::path camera = folder / photo.stem().concat(".JPG");
    std::ofstream(camera, std::ios::binary) << "of the camera";
    application.open(photo);
    script.waitUntil([&] { return editor.document() && editor.document()->photo().path == photo && editor.opening().empty(); });
    script.settle();
    editor.resetAll();
    script.settle();
    const model::Size full = editor.document()->imageSize();
    const size_t before = editor.document()->history().position();

    script.key(SDLK_C);
    script.settle();
    script.press(script.onCrop(0.0f, 0.0f));
    script.move(script.onCrop(0.4f, 0.3f), true);
    script.release(script.onCrop(0.4f, 0.3f));
    script.settle();
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    const model::Size cropped = editor.document()->imageSize();
    report.check("Ctrl+E opens the export and keeps the unfinished crop as one step", window.isAsking() &&
        application.tool() == Tool::None && editor.document()->history().position() == before + 1 &&
        cropped.width < full.width, std::format("{} x {}", cropped.width, cropped.height));
    report.check("a subfolder is suggested, beside the JPEG of the camera", window.note(0) ==
        core::toUtf8(folder / "Export") && !fs::exists(folder / "Export"), window.note(0));

    const auto focused = [&] { return application.ui().context().GetFocusElement(); };
    bool stays = true;
    bool reached_slider = false;
    for (int i = 0; i < 9; ++i)
    {
        script.key(SDLK_TAB);
        script.settle();
        stays &= focused()->GetOwnerDocument() == &application.dialogs().document();
        if (focused()->GetTagName() == "input")
        {
            reached_slider = true;
            script.key(SDLK_LEFT);
            script.settle();
        }
    }
    report.check("Tab stays in the dialog and the arrow keys move the quality", stays && reached_slider &&
        window.text(QUALITY) == "98", window.text(QUALITY));

    const uint64_t number = application.dialogs().number();
    window.find(".setting[field=\"1\"] .opener")->Focus(true);
    script.key(SDLK_RETURN);
    script.settle();
    const bool list = application.dialogs().isMenu();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Esc closes only the list over the dialog", list && !application.dialogs().isMenu() && window.isAsking() &&
        application.dialogs().number() == number && focused()->IsClassSet("opener"));
    script.key(SDLK_RETURN);
    script.settle();
    script.key(SDLK_UP);
    script.key(SDLK_RETURN);
    script.settle();
    const bool in_field = focused()->GetTagName() == "input";
    script.type("7");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("another size is typed, and a wrong one is explained", in_field && window.isAsking() &&
        !window.text(".dialog-problem").empty(), window.text(".dialog-problem"));
    script.type("00");
    script.settle();
    const int frames = application.framesDrawn();
    script.runFor(1500);
    report.check("the open export dialog draws nothing but the caret", application.framesDrawn() - frames <= 4,
        std::format("{} frames", application.framesDrawn() - frames));

    const fs::path first = folder / "Export" / photo.stem().concat(".jpg");
    const bool ended = window.run();
    const model::Size size = sizeOf(first);
    report.check("the export has the crop and the chosen size", ended && std::max(size.width, size.height) == 700 &&
        std::abs(float(size.width) / float(size.height) - float(cropped.width) / float(cropped.height)) < 0.01f,
        std::format("{} x {}, {}", size.width, size.height, window.text(".dialog-content p")));
    const std::string first_content = contentOf(first);
    script.key(SDLK_RETURN);
    script.settle();
    report.check("Enter closes the result", !application.dialogs().isOpen());

    editor.set(model::ParamId::exposure, 1.0f);
    script.click(script.middleOf(script.find("#export-button")));
    script.settle();
    const bool remembered = window.isAsking() && window.find(".setting[field=\"1\"] input.text")->IsVisible(true) &&
        window.text(QUALITY) == "98";
    window.run();
    const fs::path second = folder / "Export" / photo.stem().concat(" (2).jpg");
    const std::string second_content = contentOf(second);
    report.check("the button remembers the settings, and an existing file is kept", remembered &&
        contentOf(first) == first_content && !second_content.empty() && second_content != first_content);
    script.key(SDLK_ESCAPE);
    script.settle();

    editor.set(model::ParamId::exposure, -1.0f);
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    application.exporting().useFolder(folder);
    script.settle();
    window.choose(4, 2);
    window.run();
    report.check("the JPEG of the camera is never replaced", contentOf(camera) == "of the camera" &&
        fs::exists(folder / photo.stem().concat(" (2).jpg")), window.text(".dialog-content p"));
    script.key(SDLK_ESCAPE);
    script.settle();
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    report.check("replacing has to be chosen each time", window.choice(4) == application.texts()("export.add_number") &&
        window.note(0) == core::toUtf8(folder));
    window.choose(0, 1);
    window.choose(4, 2);
    window.run();
    report.check("then the newest edits replace the earlier export", !contentOf(first).empty() &&
        contentOf(first) != first_content && contentOf(second) == second_content);
    script.key(SDLK_ESCAPE);
    script.settle();

    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    window.choose(2, 2);
    const bool has_quality = window.find(".setting[field=\"4\"]") || !window.text(".setting .number").empty();
    window.run();
    const std::string tiff = contentOf(folder / "Export" / photo.stem().concat(".tif"));
    report.check("a TIFF has no JPEG quality, and it is written beside the JPEG", !has_quality && tiff.starts_with("II*") &&
        !contentOf(first).empty(), std::format("{} bytes, {}", tiff.size(), window.text(".dialog-content p")));
    script.key(SDLK_ESCAPE);
    script.settle();

    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    window.choose(2, 1);
    application.exporting().useFolder(folder / "gone");
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !window.text(".dialog-problem").empty(); }, 3000.0);
    report.check("a folder that is gone is explained", window.isAsking() && !fs::exists(folder / "gone"),
        window.text(".dialog-problem"));
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Esc closes the export dialog", !application.dialogs().isOpen());
    editor.resetAll();
    script.settle();
}

void checkGalleryExport(Application & application, Script & script, Report & report)
{
    ExportWindow window(application, script);
    const Gallery & gallery = application.gallery();
    std::vector<model::PhotoId> photos;
    for (const int photo : gallery.shown())
        if (gallery.photos()[size_t(photo)].stamp.size > 1'000'000)
            photos.push_back({gallery.photos()[size_t(photo)].stamp.path});
    application.exporting().ask(photos);
    script.settle();
    const fs::path folder = photos.front().path.parent_path() / "check of the export";
    fs::remove_all(folder);
    fs::create_directories(folder);
    application.exporting().useFolder(folder);
    window.choose(1, 5);
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !fs::is_empty(folder); }, 30000.0);
    const bool has_progress = window.find(".dialog-progress") && !window.isAsking();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("an export goes on in the background", !application.dialogs().isOpen() &&
        application.workspace().jobs().isRunning(core::JobKind::Export));
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    window.click(".dialog-buttons > div:nth-child(2) button");
    script.waitUntil([&] { return application.workspace().jobs().isIdle(); }, 30000.0);
    script.settle();
    const auto written = std::distance(fs::directory_iterator(folder), fs::directory_iterator());
    report.check("exporting several photos shows its progress and can be stopped", photos.size() > 4 && has_progress &&
        written > 0 && size_t(written) < photos.size() &&
        window.text(".dialog-title") == application.texts()("export.stopped"),
        std::format("{} of {}: {}", written, photos.size(), window.text(".dialog-content p")));
    script.key(SDLK_RETURN);
    script.settle();
    fs::remove_all(folder);
}

void showExport(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    ExportWindow window(application, script);
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    save("export_" + name);
    window.click(".setting[field=\"1\"] .opener");
    save("export_list_" + name);
    script.key(SDLK_UP);
    script.key(SDLK_RETURN);
    script.settle();
    script.type("5");
    script.key(SDLK_RETURN);
    save("export_size_" + name);
    window.choose(1, 5);
    window.choose(4, 2);
    window.run();
    save("export_done_" + name);
    script.key(SDLK_RETURN);
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    window.choose(1, 1);
    script.key(SDLK_ESCAPE);
    script.settle();
}
}
