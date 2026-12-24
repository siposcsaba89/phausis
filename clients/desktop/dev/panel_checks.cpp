#include "dev/script.h"

#include <format>
#include "dev/report.h"

namespace desktop::dev
{
int runPanelCheck(Application & application, Script & script, bool was_restarted)
{
    const auto order = [&] {
        Rml::ElementList sections;
        application.ui().document().QuerySelectorAll(sections, ".settings .section[section]");
        std::string ids;
        for (Rml::Element * section : sections)
            if (section->IsVisible())
                ids += section->GetAttribute<Rml::String>("section", "") + " ";
        return ids;
    };
    const auto title = [&](const char * section) {
        Rml::Element * element = script.find(std::format(".section[section=\"{}\"] .fold", section));
        element->ScrollIntoView();
        script.settle();
        return element;
    };
    const auto choose = [&](int item) {
        script.settle();
        const bool is_open = application.dialogs().isMenu();
        script.click(script.middleOf(application.dialogs().document().QuerySelector(
            std::format("#menu > div:nth-child({}) button", item))));
        script.settle();
        return is_open;
    };
    const std::string standard = "profile white_balance light curve colour detail lens ";
    const std::string moved = "profile white_balance curve light colour detail lens ";
    Report report;
    script.settle();
    if (was_restarted)
    {
        report.check("the order is the same after a restart", order() == moved, order());
        title("curve")->Focus(true);
        script.key(SDLK_APPLICATION);
        const bool is_open = choose(3);
        report.check("the menu key opens the menu, and it brings the original order back", is_open && order() == standard, order());
        return report.finish();
    }
    report.check("the standard order, with the curve and the lens folded", order() == standard &&
        !script.find("#curve")->IsVisible(true) && !script.control("fringe_correction")->IsVisible(true) &&
        script.control("sharpening")->IsVisible(true), order());
    script.click(script.middleOf(title("curve")));
    script.rightClick(script.middleOf(title("curve")));
    const bool is_open = choose(1);
    report.check("the menu moves the curve above the light", is_open && order() == moved, order());
    script.find("#curve")->ScrollIntoView();
    script.settle();
    script.click(script.onCurve(0.5f, 0.7f));
    script.settle();
    const size_t points = application.editor().shownState()->tone.curve.points.size();
    report.check("the curve works there", points == 3 && application.ui().isCurveVisible(), std::format("{} points", points));
    title("light");
    script.enter("exposure", "0.5");
    script.key(SDLK_RETURN);
    script.settle();
    report.check("so does a slider below it", application.editor().shownState()->tone.exposure == 0.5f &&
        script.textOf("exposure").starts_with("+0.5"), script.textOf("exposure"));
    report.check("the UI files have no problems", application.ui().warnings() == 0);
    return report.finish();
}
}
