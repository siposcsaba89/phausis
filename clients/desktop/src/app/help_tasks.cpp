#include "app/help_tasks.h"

#include <SDL3/SDL_misc.h>
#include "app/dialogs.h"
#include "app/resources.h"
#include "logic/messages.h"
#include <system/other_programs.h>

namespace desktop
{
HelpTasks::HelpTasks(const Shared & shared) : m_shared(shared)
{
}

void HelpTasks::addActions(Actions & actions)
{
    actions.add("open_manual", {[this] { openManual(); }});
}

bool HelpTasks::openList(std::string_view name, Rml::Element & button)
{
    if (name != "help")
        return false;
    const auto run = [this](Action action) { return [this, action] { m_shared.actions.run(action); }; };
    m_shared.dialogs.showList(button, {{.label = m_shared.texts("help.manual"), .action = run("open_manual"), .keys = m_shared.keyOf("open_manual")},
        {.label = m_shared.texts("help.report"), .action = run("problem_report"), .keys = m_shared.keyOf("problem_report")},
        {.label = m_shared.texts("help.feedback"), .action = run("feedback"), .keys = m_shared.keyOf("feedback")}});
    return true;
}

void HelpTasks::openManual() const
{
    const std::filesystem::path folder = programFolder() / "manual";
    for (const std::string & language : {m_shared.texts.language(), std::string(Texts::ENGLISH)})
        if (std::error_code ignored; system::showManual(language) || (std::filesystem::exists(folder / (language + ".html"), ignored) &&
            SDL_OpenURL(fileUrl(folder / (language + ".html")).c_str())))
            return;
    m_shared.tell(simple("notice.no_manual"));
}
}
