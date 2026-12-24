#include "dev/script.h"

#include <format>
#include "dev/report.h"

namespace desktop::dev
{
void checkHistory(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    Dialogs & dialogs = application.dialogs();
    editor.resetAll();
    script.settle();
    const size_t start = editor.document()->history().position();
    for (const float exposure : {1.0f, 2.0f, 3.0f})
        editor.set(model::ParamId::exposure, exposure);
    script.settle();
    const auto exposure = [&] { return editor.shownState()->tone.exposure; };
    const auto position = [&] { return editor.document()->history().position(); };
    const auto row = [&](int number) {
        return dialogs.document().QuerySelector(std::format("#menu > div:nth-child({}) button", number));
    };
    const auto looks = [&](int number) {
        return std::string(row(number)->IsClassSet("on") ? "on" : "") + (row(number)->IsClassSet("undone") ? "undone" : "");
    };

    script.click(script.middleOf(script.find("#history-button")));
    script.settle();
    const std::string newest = row(1)->QuerySelector(".name")->GetInnerRML();
    report.check("the list of steps starts with the newest", dialogs.isMenu() && newest == "Exposure +3.00 EV" && looks(1) == "on", newest);
    const uint64_t picture = application.shownPicture();
    script.click(script.middleOf(row(3)));
    script.settle();
    report.check("a click goes to the step and leaves the list open", dialogs.isMenu() && exposure() == 1.0f &&
        position() == start + 1 && application.shownPicture() > picture && looks(1) == "undone" && looks(3) == "on");
    const int frames = application.framesDrawn();
    script.rest();
    const int saved = application.framesDrawn();
    script.runFor(500);
    report.check("the open list draws nothing at rest", application.framesDrawn() == saved, std::format("{} to save", saved - frames));
    script.key(SDLK_UP);
    script.key(SDLK_RETURN);
    script.settle();
    const float moved_to = exposure();
    const bool by_key = moved_to == 2.0f && dialogs.isMenu();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("the arrow keys and Enter too, Escape closes", by_key && !dialogs.isOpen(), std::format("{} EV", moved_to));
    script.key(SDLK_Y, SDL_KMOD_LCTRL);
    script.settle();
    const bool redone = exposure() == 3.0f;
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("undo and redo go on from there", redone && exposure() == 1.0f);
    script.key(SDLK_C);
    script.settle();
    script.key(SDLK_H, SDL_KMOD_LCTRL);
    script.settle();
    const bool closed_for_crop = !dialogs.isOpen() && script.find("#history-button")->IsClassSet("off");
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("there is no list while the crop tool is open", closed_for_crop);
    editor.resetAll();
    script.settle();
}
}
