#include "dev/script.h"

#include "dev/report.h"

namespace desktop::dev
{
int runReportCheck(Application & application, Script & script)
{
    Report report;
    const auto find = [&](const std::string & selector) { return application.dialogs().document().QuerySelector(selector); };
    const auto text = [&](const std::string & selector) {
        const Rml::Element * element = find(selector);
        return element ? element->GetInnerRML() : std::string();
    };
    const auto press = [&](const std::string & selector) {
        script.click(script.middleOf(find(selector)));
        script.settle();
    };
    const auto openHelp = [&] {
        script.click(script.middleOf(script.find("#manual-button")));
        script.settle();
    };
    report.check("the window tells that it ended unexpectedly", application.dialogs().isDialog() &&
        text(".dialog-title") == application.texts()("report.crash_title"), text(".dialog-title"));
    script.key(SDLK_ESCAPE);
    script.settle();
    openHelp();
    report.check("the help button has a menu", application.dialogs().isMenu() && !application.dialogs().isDialog());
    press("#menu div:nth-child(2) button");
    report.check("it opens the problem report", text(".dialog-title") == application.texts()("report.title"));
    if (find(".switch"))
    {
        report.check("without the photo at first", !find(".switch")->IsClassSet("on"), text(".setting-label"));
        press(".switch");
    }
    script.key(SDLK_RETURN);
    const auto is_done = [&] { return text(".dialog-title") == application.texts()("report.done"); };
    report.check("the report is written", script.waitUntil(is_done, 20000.0), text(".dialog-content p"));
    script.key(SDLK_RETURN);
    script.settle();
    report.check("Enter closes the result", !application.dialogs().isOpen());
    return report.finish();
}
}
