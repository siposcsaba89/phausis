#include "dev/script.h"

#include <format>
#include "dev/report.h"

namespace desktop::dev
{
void checkCounts(Application & application, Script & script, Report & report)
{
    const auto shares = [&] {
        return script.find(".clipping .shadows")->GetInnerRML() + script.find(".clipping .highlights")->GetInnerRML();
    };
    const model::Rect all;
    application.editor().resetAll();
    application.editor().set(model::ParamId::exposure, 1.0f);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    const std::string fitted = shares();
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    report.check("zooming keeps the numbers of the whole photo", application.view().region() != all && shares() == fitted, fitted);
    application.editor().set(model::ParamId::exposure, 2.0f);
    script.settle();
    const std::string edited = shares();
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    script.settle();
    report.check("an edit changes them while zoomed in, and zooming out does not", edited != fitted && shares() == edited, edited);
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
    script.click(script.middleOf(script.find("histogram .area")));
    script.settle();
    const std::string part = shares();
    script.click(script.middleOf(script.find("histogram .area")));
    script.settle();
    report.check("the switch in the histogram counts the visible part", part != edited && shares() == edited, part);
    script.key(SDLK_0, SDL_KMOD_LCTRL);
    application.editor().resetAll();
    script.settle();
}
}
