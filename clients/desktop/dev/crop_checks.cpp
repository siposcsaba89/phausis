#include "dev/script.h"

#include <cmath>
#include <format>
#include "dev/report.h"
#include "logic/messages.h"

namespace desktop::dev
{
void checkCrop(Application & application, Script & script, Report & report, const std::filesystem::path & photo,
    const std::filesystem::path & other)
{
    Editor & editor = application.editor();
    const auto framing = [&] { return editor.shownState()->framing; };
    const auto history = [&] { return editor.document()->history().position(); };
    const auto in_crop = [&] { return application.tool() == Tool::Crop && script.find("#crop")->IsVisible(true); };
    const auto drag = [&](float from_x, float from_y, float x, float y) {
        const model::Point start = script.onCrop(from_x, from_y);
        script.press(start);
        script.move({start.x + x * 0.5f, start.y + y * 0.5f}, true);
        script.runFor(30);
        script.release({start.x + x, start.y + y});
        script.settle();
    };
    const auto click = [&](const std::string & selector) {
        script.click(script.middleOf(script.find(selector)));
        script.settle();
    };
    const auto openAgain = [&](const std::filesystem::path & file) {
        application.open(file);
        script.waitUntil([&] { return editor.document()->photo().path.filename() == file.filename() &&
            editor.opening().empty(); });
        script.settle();
    };
    openAgain(photo);
    editor.resetAll();
    script.settle();
    const size_t before = history();

    script.key(SDLK_C);
    script.settle();
    report.check("C starts the crop tool", in_crop() && !script.control("exposure")->IsVisible(true) &&
        !application.ui().isCurveVisible());
    const uint64_t pictures = application.requestedPicture();
    drag(1.0f, 1.0f, -150.0f, -90.0f);
    const color::Crop first = framing().crop;
    drag(0.5f, 0.5f, 5000.0f, 20.0f);
    const color::Crop moved = framing().crop;
    report.check("dragging the frame needs no new picture", first != color::Crop() && moved != first &&
        application.requestedPicture() == pictures && history() == before);
    script.rest();
    const int idle = application.framesDrawn();
    script.runFor(1500);
    report.check("nothing is drawn at rest in the crop tool", application.framesDrawn() == idle,
        std::format("{} frames", application.framesDrawn() - idle));

    script.press(script.onThumb("angle"));
    script.move(script.onRail("angle", 0.58f), true);
    script.runFor(50);
    report.check("the photo turns with the slider", std::abs(framing().angle - 7.2f) < 0.5f &&
        application.requestedPicture() == pictures, std::format("{} degrees", framing().angle));
    script.key(SDLK_ESCAPE);
    script.release(script.onRail("angle", 0.58f));
    script.settle();
    report.check("Escape cancels only the drag", in_crop() && framing().angle == 0.0f && framing().crop == moved);
    script.enter("angle", "-3,5");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("an angle can be typed", in_crop() && framing().angle == -3.5f, script.textOf("angle"));
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    const bool back = framing() == color::Framing{first};
    for (int i = 0; i < 5; ++i)
        script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    const bool start = in_crop() && framing() == color::Framing();
    for (int i = 0; i < 5; ++i)
        script.key(SDLK_Y, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+Z and Ctrl+Y step through the frames", back && start && in_crop() &&
        framing() == color::Framing{moved, -3.5f});
    script.key(SDLK_RETURN);
    script.settle();
    const model::Size size = editor.document()->imageSize();
    report.check("Enter makes one step of all this", application.tool() == Tool::None && history() == before + 1 &&
        framing() == color::Framing{moved, -3.5f} && size.width < 5000 &&
        stepLabel(application.texts(), editor.undoStep()) == "Crop", std::format("{} x {}", size.width, size.height));

    click(".tool-row button:nth-child(2)");
    click(".ratios button:nth-child(3)");
    const model::Size square = editor.document()->imageSize(*editor.shownState());
    click(".turns .left");
    report.check("a square and a turn in the panel", std::abs(square.width - square.height) <= 1 &&
        framing().turn == 270, std::format("{} x {}", square.width, square.height));
    click(".buttons .cancel");
    report.check("Cancel drops them", application.tool() == Tool::None && framing() == color::Framing{moved, -3.5f} &&
        history() == before + 1);

    script.key(SDLK_R);
    script.key(SDLK_R);
    script.key(SDLK_R, SDL_KMOD_LSHIFT);
    script.settle();
    report.check("R turns the photo, one step each", framing().turn == 90 && history() == before + 4);

    script.key(SDLK_C);
    script.settle();
    drag(0.0f, 0.0f, 40.0f, 40.0f);
    const color::Framing last = framing();
    script.key(SDLK_W);
    script.settle();
    report.check("another tool keeps the crop", application.tool() == Tool::Picker && framing() == last &&
        history() == before + 5);
    script.key(SDLK_C);
    script.settle();
    drag(0.0f, 0.0f, 30.0f, 30.0f);
    const color::Framing unfinished = framing();
    openAgain(other);
    openAgain(photo);
    report.check("another photo keeps the unfinished crop", application.tool() == Tool::None && framing() == unfinished &&
        framing() != last && history() == before + 6);
    script.key(SDLK_C);
    script.settle();
    drag(0.0f, 0.0f, 20.0f, 20.0f);
    const color::Framing before_gallery = framing();
    script.key(SDLK_G);
    script.settle();
    script.key(SDLK_E);
    script.settle();
    report.check("the gallery keeps it too", framing() == before_gallery && framing() != unfinished &&
        history() == before + 7);

    script.key(SDLK_C);
    script.settle();
    drag(0.0f, 0.0f, 20.0f, 20.0f);
    const color::Framing before_dialog = framing();
    script.key(SDLK_F2);
    script.settle();
    report.check("a file dialog keeps it as well", application.dialogs().isOpen() && application.tool() == Tool::None &&
        framing() == before_dialog && framing() != before_gallery && history() == before + 8);
    script.key(SDLK_ESCAPE);
    script.settle();

    script.key(SDLK_W);
    script.settle();
    const size_t before_pick = history();
    const model::Point middle = script.middleOf(script.find("#photo"));
    script.press(middle);
    script.key(SDLK_R);
    script.release(middle);
    script.settle();
    report.check("the picker refuses a click on the old crop", history() == before_pick + 1 && editor.notice() &&
        !editor.shownState()->white_balance.custom);
    script.key(SDLK_ESCAPE);
    editor.dismissNotice();
    editor.resetAll();
    script.settle();
}
}
