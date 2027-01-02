#include "dev/script.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <core/param_list.h>
#include "dev/report.h"
#include "logic/messages.h"

namespace desktop::dev
{
namespace
{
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
    const auto undo_label = [&] { return stepLabel(application.texts(), editor.undoStep()); };
    const auto notice = [&] {
        const Message message = editor.notice();
        return message ? message(application.texts()) : std::string();
    };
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
    const std::vector<std::string_view> missing = application.actions().missing();
    report.check("every action does something", missing.empty(), missing.empty() ? std::string() : std::string(missing.front()));
    report.check("starts without a photo", !editor.document() && application.isInGallery() &&
        script.find("#library .empty button"));
    application.open(folder / "IMG_7784.CR2");
    report.check("a photo opens", script.settle() && name() == "IMG_7784.CR2" && application.shownPicture() > 0 &&
        !application.isInGallery());
    bool all = true;
    for (const core::ParamInfo & info : core::paramList())
        all &= info.id == model::ParamId::crop || info.id == model::ParamId::angle || info.id == model::ParamId::turn ||
            info.id == model::ParamId::spots || info.id == model::ParamId::local_adjustments ||
            script.control(std::string(info.name)) != nullptr;
    report.check("every setting outside the tools has a control", all);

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
    report.check("the field shows the value", script.textOf("exposure").starts_with(std::format("{:+.2f}", exposure())),
        script.textOf("exposure"));
    const bool waits = editor.saveState() == SaveState::Waiting;
    const int before_saving = application.framesDrawn();
    report.check("the edit is saved", script.rest() && editor.saveState() == SaveState::Saved);
    report.check("and the window says so with one frame", !waits || (application.framesDrawn() == before_saving + 1 &&
        script.find(".save")->GetInnerRML() == application.texts()("save.saved")), script.find(".save")->GetInnerRML());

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
    report.check("text that is no number", exposure() == 1.25f && editor.notice(), notice());
    script.enter("exposure", "99");
    script.click(script.middleOf(script.find("#topbar .mark")));
    script.settle();
    report.check("a value outside the range", exposure() == 1.25f && editor.notice(), notice());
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

    Rml::Element * custom = script.control("white_balance_mode")->QuerySelector(".choices div:nth-child(2) button");
    script.click(script.middleOf(custom));
    script.settle();
    report.check("a choice", custom->IsClassSet("on") && undo_label() == "White balance", undo_label());

    const size_t before_profile = history();
    const color::ProfileId first_profile = editor.shownState()->profile;
    script.click(script.middleOf(script.control("profile")->QuerySelector(".opener")));
    script.settle();
    const auto profiles = [&] {
        Rml::ElementList items;
        application.dialogs().document().QuerySelectorAll(items, "#menu button");
        return items;
    };
    const auto isMarked = [](Rml::Element * item) { return item->IsClassSet("on"); };
    report.check("the list marks one profile", application.dialogs().isMenu() &&
        profiles().size() == editor.document()->profiles().list().size() + 1 && // the last item learns a look
        std::ranges::count_if(profiles(), isMarked) == 1 && isMarked(application.ui().context().GetFocusElement()));
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Escape closes the list", !application.dialogs().isOpen() && history() == before_profile);
    if (editor.document()->profiles().list().size() > 1)
    {
        script.key(SDLK_RETURN);
        script.settle();
        script.key(SDLK_UP);
        script.key(SDLK_RETURN);
        script.settle();
        report.check("the keyboard chooses another profile, one entry in the history",
            editor.shownState()->profile != first_profile && history() == before_profile + 1 && undo_label() == "Profile" &&
            !application.dialogs().isOpen());
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
        report.check("undo brings the first profile back", editor.shownState()->profile == first_profile);
    }
    const auto curve = [&] { return editor.shownState()->tone.curve.points; };
    const auto title = [&](const char * section) {
        return script.find(std::format(".section[section=\"{}\"] .fold", section));
    };
    title("curve")->ScrollIntoView();
    script.settle();
    script.click(script.middleOf(title("curve")));
    script.settle();
    const size_t before_curve = history();
    script.click(script.onCurve(0.5f, 0.5f));
    script.settle();
    report.check("a click adds a point to the curve", curve().size() == 3 && history() == before_curve + 1 &&
        undo_label() == "Tone curve");
    script.press(script.onCurve(0.5f, 0.5f));
    script.move(script.onCurve(0.6f, 0.3f), true);
    script.runFor(50);
    script.move(script.onCurve(1.5f, 0.7f), true);
    script.runFor(50);
    report.check("a dragged point is a preview, and far outside it is gone", curve().empty() &&
        history() == before_curve + 1);
    script.move(script.onCurve(0.5f, 0.7f), true);
    script.release(script.onCurve(0.5f, 0.7f));
    script.settle();
    report.check("the drag is one entry in the history", curve().size() == 3 && curve()[1].y() > 0.65f &&
        history() == before_curve + 2);
    script.press(script.onCurve(0.5f, 0.7f));
    script.move(script.onCurve(0.3f, 0.2f), true);
    script.runFor(50);
    script.key(SDLK_ESCAPE);
    script.release(script.onCurve(0.3f, 0.2f));
    script.settle();
    report.check("Escape cancels the drag of a point", curve().size() == 3 && curve()[1].y() > 0.65f &&
        history() == before_curve + 2);
    script.runFor(600);
    script.click(script.onCurve(0.5f, 0.7f));
    script.settle();
    for (int i = 0; i < 4; ++i)
        script.keyDown(SDLK_LEFT);
    script.keyUp(SDLK_LEFT);
    script.settle();
    report.check("arrow keys move the point and not the photo", curve().size() == 3 &&
        std::abs(curve()[1].x() - 0.46f) < 0.01f && history() == before_curve + 3 && name() == "IMG_7784.CR2");
    script.click(script.middleOf(script.find(".scope")));
    script.runFor(600);
    script.doubleClick(script.onCurve(0.46f, 0.7f));
    script.settle();
    report.check("a double-click removes the point", curve().empty() && history() == before_curve + 4);

    const auto help = [&] { return script.find("#help")->IsVisible(); };
    Rml::Element * help_button = script.find(".help-button[topic=\"curve\"]");
    const auto pressHelp = [&] {
        script.click(script.middleOf(help_button));
        script.settle();
        return help();
    };
    const size_t before_help = history();
    bool opens = pressHelp();
    opens &= script.rest();
    const int before_reading = application.framesDrawn();
    script.runFor(1500);
    report.check("an open explanation draws nothing", opens && application.framesDrawn() == before_reading);
    bool closes = !pressHelp();
    opens &= pressHelp();
    script.key(SDLK_ESCAPE);
    script.settle();
    closes &= !help();
    opens &= pressHelp();
    script.click(script.middleOf(script.find("#topbar .mark")));
    script.settle();
    closes &= !help();
    report.check("a second click, Escape and a click elsewhere close it", opens && closes);
    script.click(script.middleOf(script.find(".background button:nth-child(2)")));
    script.settle();
    report.check("the histogram of the curve is no edit", application.curve().background() ==
        CurveBackground::BeforeAndAfter && history() == before_help);
    script.click(script.middleOf(script.find(".background button:nth-child(1)")));

    title("light")->ScrollIntoView();
    script.settle();
    script.enter("exposure", "0,5");
    pressHelp();
    title("light")->ScrollIntoView();
    script.settle();
    script.click(script.middleOf(title("light")));
    script.settle();
    report.check("a click on a title folds the section and enters the typed value", exposure() == 0.5f && !help() &&
        !script.control("exposure")->IsVisible(true) && title("light")->QuerySelector(".dot")->IsVisible(true));
    title("light")->Focus(true);
    script.key(SDLK_RETURN);
    script.settle();
    bool by_key = script.control("exposure")->IsVisible(true);
    script.key(SDLK_SPACE);
    script.settle();
    by_key &= !script.control("exposure")->IsVisible(true);
    script.key(SDLK_SPACE);
    script.settle();
    report.check("Enter and Space fold it too", by_key && script.control("exposure")->IsVisible(true));
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    script.click(script.middleOf(title("curve")));
    script.settle();
    report.check("a folded curve is not calculated", script.find("#curve") && !application.ui().isCurveVisible());
    script.click(script.middleOf(title("curve")));
    script.settle();
    title("curve")->ScrollIntoView();
    script.rest();

    const auto label = [&] { return script.find("#label")->IsVisible(); };
    const model::Point on_switch = script.middleOf(script.find(".background button:nth-child(3)"));
    script.move(on_switch);
    script.runFor(400);
    const int before_label = application.framesDrawn();
    const bool early = label();
    script.runFor(1500);
    report.check("a label appears after a moment and with one frame", !early && label() &&
        application.framesDrawn() == before_label + 1);
    script.wheel(-0.1f, on_switch);
    script.runFor(1000);
    bool hides = !label();
    script.move(script.onThumb("sharpening"));
    script.move(on_switch, true);
    script.runFor(1000);
    hides &= !label();
    report.check("scrolling and dragging hide it", hides);

    Rml::Element * settings = script.find(".settings");
    const float scrolled = settings->GetScrollTop();
    settings->SetScrollTop(0.0f);
    script.settle();
    const Rml::Vector2f corner = settings->GetAbsoluteOffset(Rml::BoxArea::Border);
    const model::Point bar{corner.x + settings->GetOffsetWidth() - 4.0f, corner.y + 12.0f};
    script.press(bar);
    script.settle();
    int followed = 0;
    for (int i = 1; i <= 8; ++i)
    {
        const float before = settings->GetScrollTop();
        const int frames = application.framesDrawn();
        script.move({bar.x, bar.y + 5.0f * float(i)}, true);
        script.runFor(40);
        followed += settings->GetScrollTop() > before && application.framesDrawn() > frames;
    }
    script.release({bar.x, bar.y + 40.0f});
    report.check("the panel follows its scroll bar at every step", followed == 8, std::format("{} of 8", followed));
    settings->SetScrollTop(scrolled);
    script.settle();

    script.key(SDLK_J);
    script.settle();
    report.check("J marks clipped areas", application.graphics().picture().marks_clipping);
    script.key(SDLK_J);
    script.rest();
    const int before_rest = application.framesDrawn();
    script.runFor(2000);
    report.check("nothing is drawn at rest", application.framesDrawn() == before_rest,
        std::format("{} frames", application.framesDrawn() - before_rest));

    const model::Point middle{float(application.view().canvas().width) * 0.5f + 20.0f,
                              float(application.view().canvas().height) * 0.5f + 70.0f};
    script.wheel(3, middle);
    script.settle();
    report.check("the wheel zooms", !application.view().isFit());
    script.click(script.middleOf(script.find(".zoombar .full")));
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

    if (!test_renderer)
    {
        const auto temperature = [&] { return script.textOf("temperature"); };
        const std::string old_temperature = temperature();
        const size_t before_pick = history();
        script.key(SDLK_W);
        script.settle();
        report.check("W starts the picker", application.tool() == Tool::Picker && script.find("#pick-hint")->IsVisible());
        script.click(middle);
        script.waitUntil([&] { return history() != before_pick; });
        script.settle();
        const std::string picked = temperature();
        report.check("a click in the photo sets the white balance once", history() == before_pick + 1 &&
            picked != old_temperature && undo_label() == "White balance" && application.tool() == Tool::Picker, picked);
        script.runFor(600);
        script.key(SDLK_1, SDL_KMOD_LCTRL);
        script.settle();
        const model::Rect before_move = application.view().region();
        script.press(middle);
        script.move({middle.x + 90.0f, middle.y}, true);
        script.move({middle.x + 150.0f, middle.y}, true);
        script.release({middle.x + 150.0f, middle.y});
        script.settle();
        report.check("the photo can be moved while picking", history() == before_pick + 1 &&
            application.view().region().x < before_move.x);
        script.key(SDLK_0, SDL_KMOD_LCTRL);
        script.key(SDLK_ESCAPE);
        script.settle();
        script.click(middle);
        script.settle();
        report.check("Escape ends the picker", application.tool() == Tool::None && history() == before_pick + 1);
        script.find(".white-balance .auto")->ScrollIntoView();
        script.settle();
        script.click(script.middleOf(script.find(".white-balance .auto")));
        script.waitUntil([&] { return history() != before_pick + 1; });
        script.settle();
        report.check("the automatic white balance is one entry", history() == before_pick + 2 &&
            undo_label() == "White balance" && temperature() != picked && !editor.isMeasuring(), temperature());
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
        script.settle();
        report.check("undo brings the picked one back", temperature() == picked);
    }

    application.open(folder / "IMG_7253.CR2");
    application.open(folder / "IMG_7784.CR2");
    application.open(folder / "IMG_7253.CR2");
    script.runFor(5);
    application.open(folder / "IMG_7784.CR2");
    script.settle();
    report.check("the last photo opened wins", name() == "IMG_7784.CR2");
    const auto isPortrait = [&] { return application.view().size().height > application.view().size().width; };
    const bool first_is_portrait = isPortrait();
    application.open(folder / "IMG_7253.CR2");
    script.settle();
    report.check("a portrait and a landscape photo have different shapes", isPortrait() != first_is_portrait);
    for (const char * file : {"no_photo.CR2", "cut_off.CR2", "missing.CR2"})
    {
        application.open(folder / file);
        script.settle();
        report.check(std::string("a bad file, ") + file, name() == "IMG_7253.CR2" && editor.notice(),
            notice());
    }
    static const std::string dropped = core::toUtf8(folder / "IMG_7784.CR2");
    SDL_Event drop{};
    drop.type = SDL_EVENT_DROP_FILE;
    drop.drop.data = dropped.c_str();
    SDL_PushEvent(&drop);
    script.settle();
    report.check("a dropped file, and its saved edits", name() == "IMG_7784.CR2" && history() > 0 &&
        !editor.notice(), notice());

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
    if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN))
    {
        SDL_MaximizeWindow(window);
        SDL_SyncWindow(window);
        script.settle();
        report.check("maximised", script.find("#topbar .maximise icon[name=\"restore\"]")->IsVisible());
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
    }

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

    checkCrop(application, script, report, folder / "IMG_7784.CR2", folder / "IMG_7253.CR2");
    if (!test_renderer)
        checkBefore(application, script, report);
    if (!test_renderer)
        checkCounts(application, script, report);
    checkMap(application, script, report);
    checkComparison(application, script, report);
    checkSpots(application, script, report);
    checkGradients(application, script, report);
    checkPresets(application, script, report);
    checkHistory(application, script, report);
    checkExport(application, script, report, folder / "IMG_7784.CR2");
    report.check("the UI files have no problems", application.ui().warnings() == 0,
        std::format("{} messages", application.ui().warnings()));
    script.wheel(2, middle);
    script.runFor(30);
    const int result = report.finish();
    script.key(SDLK_C);
    script.runFor(100);
    script.press(script.onCrop(0.0f, 0.0f)); // the window closes with an unfinished crop, which must be saved
    script.move(script.onCrop(0.2f, 0.2f), true);
    script.runFor(50);
    return result;
}
}
