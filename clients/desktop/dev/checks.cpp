#include "dev/script.h"

#include <cstdio>
#include <format>
#include <fstream>
#include <core/param_list.h>

namespace desktop::dev
{
namespace
{
class Report
{
public:
    void check(const std::string & name, bool passed, const std::string & details = {})
    {
        std::printf("%s  %s%s%s\n", passed ? "ok    " : "FAILED", name.c_str(), details.empty() ? "" : ": ",
            details.c_str());
        std::fflush(stdout);
        ++(passed ? m_passed : m_failed);
    }
    int finish() const
    {
        std::printf("%d passed, %d failed\n", m_passed, m_failed);
        return m_failed == 0 ? 0 : 1;
    }
private:
    int m_passed = 0;
    int m_failed = 0;
};

void writeDamagedFiles(const std::filesystem::path & photo, const std::filesystem::path & folder)
{
    std::ifstream in(photo, std::ios::binary);
    std::string start(200'000, '\0');
    in.read(start.data(), std::streamsize(start.size()));
    std::ofstream(folder / "cut_off.CR2", std::ios::binary) << start;
    std::ofstream(folder / "no_photo.CR2", std::ios::binary) << "this is not a photo";
}
}

int runChecks(Application & application, Script & script, PreviewRenderer * test_renderer,
    const std::filesystem::path & photos)
{
    using namespace std::chrono_literals;
    Report report;
    Editor & editor = application.editor();
    const auto exposure = [&] { return editor.shownState()->tone.exposure; };
    const auto undo_label = [&] { return editor.undoLabel(); };
    const auto history = [&] { return editor.document()->history().position(); };
    const auto name = [&] {
        return editor.document() ? editor.document()->photo().path.filename().string() : std::string();
    };
    const std::filesystem::path folder = photos / std::filesystem::path(u8"pr\u00F3ba f\u0171");
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    for (const char * file : {"IMG_7784.CR2", "IMG_7253.CR2"})
        std::filesystem::copy_file(photos / file, folder / file);
    writeDamagedFiles(folder / "IMG_7784.CR2", folder);

    script.settle();
    report.check("starts without a photo", !editor.document() && script.find(".empty button"));
    application.open(folder / "IMG_7784.CR2");
    report.check("a photo opens", script.settle() && name() == "IMG_7784.CR2" && application.shownPicture() > 0);
    bool all = true;
    for (const core::ParamInfo & info : core::paramList())
        all &= script.control(std::string(info.name)) != nullptr;
    report.check("every setting of the core has a control", all);

    const uint64_t before_drag = application.shownPicture();
    script.press(script.onThumb("exposure"));
    for (int i = 1; i <= 20; ++i)
    {
        script.move(script.onRail("exposure", 0.5f + 0.005f * float(i)), true);
        script.runFor(5);
    }
    report.check("a drag is a preview", editor.isChanging() && exposure() > 1.5f && history() == 0,
        std::format("{} EV", exposure()));
    script.release(script.onRail("exposure", 0.6f));
    script.settle();
    report.check("a drag is one entry in the history", history() == 1 && undo_label() == "Exposure" &&
        application.shownPicture() > before_drag + 1);
    report.check("the field shows the value", script.textOf("exposure").starts_with("+2.00"),
        script.textOf("exposure"));
    report.check("the edit is saved",
        script.waitUntil([&] { return editor.saveState() == SaveState::Saved; }));

    script.press(script.onThumb("exposure"));
    script.move(script.onRail("exposure", 0.2f), true);
    script.runFor(50);
    script.key(SDLK_ESCAPE);
    script.release(script.onRail("exposure", 0.2f));
    script.settle();
    report.check("Escape cancels a drag", std::abs(exposure() - 2.0f) < 0.02f && history() == 1);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+Z", exposure() == 0.0f);
    script.key(SDLK_Y, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+Y", exposure() > 1.9f);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    script.key(SDLK_Z, SDL_Keymod(SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT));
    script.settle();
    report.check("Ctrl+Shift+Z", exposure() > 1.9f);
    script.doubleClick(script.onThumb("exposure"));
    script.settle();
    report.check("a double-click resets", exposure() == 0.0f && !editor.isChanging());

    script.enter("exposure", "1,25");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("a value can be typed", exposure() == 1.25f && !application.ui().isTyping());
    const size_t entries = history();
    script.enter("exposure", "3");
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+Z in a field first brings the text back",
        exposure() == 1.25f && history() == entries && script.textOf("exposure").starts_with("+1.25"));
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("and then undoes the edit", exposure() == 0.0f && script.textOf("exposure").starts_with("0"),
        script.textOf("exposure"));
    script.key(SDLK_Y, SDL_KMOD_LCTRL);
    script.key(SDLK_ESCAPE);
    script.settle();
    script.enter("exposure", "bright");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("text that is no number", exposure() == 1.25f && !editor.notice().empty(), editor.notice());
    script.enter("exposure", "99");
    script.click(script.middleOf(script.find("#topbar .mark")));
    script.settle();
    report.check("a value outside the range", exposure() == 1.25f && !editor.notice().empty(), editor.notice());
    editor.dismissNotice();

    script.click(script.middleOf(script.control("exposure")->QuerySelector("input")));
    script.settle();
    const size_t before_keys = history();
    for (int i = 0; i < 5; ++i)
    {
        script.keyDown(SDLK_UP);
        script.runFor(20);
    }
    script.keyUp(SDLK_UP);
    script.settle();
    report.check("a held arrow key is one entry", exposure() > 1.7f && history() == before_keys + 1,
        std::format("{} EV", exposure()));
    script.key(SDLK_ESCAPE);

    Rml::Element * custom = script.control("white_balance_mode")->QuerySelector("button:nth-child(2)");
    script.click(script.middleOf(custom));
    script.settle();
    report.check("a choice", custom->IsClassSet("on") && undo_label() == "White balance", undo_label());

    const model::Point middle{float(application.view().canvas().width) * 0.5f + 20.0f,
                              float(application.view().canvas().height) * 0.5f + 70.0f};
    script.wheel(3, middle);
    script.settle();
    report.check("the wheel zooms", !application.view().isFit());
    script.click(script.middleOf(script.find(".zoombar button:nth-child(2)")));
    script.settle();
    const model::Rect full = application.view().region();
    report.check("100 %", application.view().zoom() == 1.0);
    script.press(middle);
    script.move({middle.x + 150.0f, middle.y + 90.0f}, true);
    script.release({middle.x + 150.0f, middle.y + 90.0f});
    script.settle();
    report.check("the photo can be moved", application.view().region().x < full.x);
    script.doubleClick(middle);
    script.settle();
    report.check("a double-click fits the photo", application.view().isFit());

    application.open(folder / "IMG_7253.CR2");
    application.open(folder / "IMG_7784.CR2");
    application.open(folder / "IMG_7253.CR2");
    script.runFor(5);
    application.open(folder / "IMG_7784.CR2");
    script.settle();
    report.check("the last photo opened wins", name() == "IMG_7784.CR2");
    application.open(folder / "IMG_7253.CR2");
    script.settle();
    report.check("a portrait photo", application.view().size().height > application.view().size().width);
    for (const char * file : {"no_photo.CR2", "cut_off.CR2", "missing.CR2"})
    {
        application.open(folder / file);
        script.settle();
        report.check(std::string("a bad file, ") + file, name() == "IMG_7253.CR2" && !editor.notice().empty(),
            editor.notice());
    }
    static const std::string dropped = core::toUtf8(folder / "IMG_7784.CR2");
    SDL_Event drop{};
    drop.type = SDL_EVENT_DROP_FILE;
    drop.drop.data = dropped.c_str();
    SDL_PushEvent(&drop);
    script.settle();
    report.check("a dropped file, and its saved edits", name() == "IMG_7784.CR2" && history() > 0 &&
        editor.notice().empty(), editor.notice());

    SDL_Window * window = application.window();
    for (const auto [width, height] : {std::pair(900, 600), {1500, 700}, {1000, 1000}, {1280, 800}})
    {
        SDL_SetWindowSize(window, width, height);
        SDL_SyncWindow(window);
        script.settle();
    }
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window, &width, &height);
    report.check("resizing", application.graphics().screen().size() == model::Size{width, height},
        std::format("{} x {}", width, height));
    SDL_MaximizeWindow(window);
    SDL_SyncWindow(window);
    script.settle();
    report.check("maximised", script.find("#maximise icon[name=\"restore\"]")->IsVisible());
    SDL_RestoreWindow(window);
    SDL_SyncWindow(window);
    script.settle();
    script.key(SDLK_F11);
    script.runFor(400);
    SDL_SyncWindow(window);
    script.settle();
    report.check("full screen", (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0);
    script.key(SDLK_ESCAPE);
    script.runFor(400);
    SDL_SyncWindow(window);
    script.settle();
    int back_width = 0;
    int back_height = 0;
    SDL_GetWindowSizeInPixels(window, &back_width, &back_height);
    report.check("and back in the old size", back_width == width && back_height == height,
        std::format("{} x {}", back_width, back_height));
    SDL_MinimizeWindow(window);
    SDL_SyncWindow(window);
    script.runFor(300);
    const int hidden_frames = application.framesDrawn();
    editor.reset(model::ParamId::exposure);
    script.runFor(300);
    report.check("no frames while minimised", application.framesDrawn() == hidden_frames);
    SDL_RestoreWindow(window);
    SDL_SyncWindow(window);
    report.check("the change appears after that", script.settle() && exposure() == 0.0f);

    if (test_renderer)
    {
        test_renderer->setDelay(250ms);
        script.press(script.onThumb("exposure"));
        const int first_frame = application.framesDrawn();
        const int first_picture = test_renderer->finished();
        for (int i = 1; i <= 60; ++i)
        {
            script.move(script.onRail("exposure", 0.5f + 0.002f * float(i)), true);
            script.runFor(16);
        }
        const int frames = application.framesDrawn() - first_frame;
        const int pictures = test_renderer->finished() - first_picture;
        script.release(script.onRail("exposure", 0.62f));
        script.settle();
        report.check("a slow renderer does not stop the window", frames > 40 && pictures < 10,
            std::format("{} frames with {} pictures", frames, pictures));
    }
    report.check("the last request is shown", application.shownPicture() == application.requestedPicture());
    application.open(folder / "IMG_7253.CR2");
    script.runFor(60);
    script.wheel(4, middle);
    script.runFor(60);
    application.open(folder / "IMG_7784.CR2");
    script.settle();
    report.check("another photo while a picture is calculated", name() == "IMG_7784.CR2" &&
        application.shownPicture() == application.requestedPicture());

    report.check("the UI files have no problems", application.ui().warnings() == 0,
        std::format("{} messages", application.ui().warnings()));
    script.wheel(2, middle);
    script.runFor(30);
    return report.finish();
}
}
