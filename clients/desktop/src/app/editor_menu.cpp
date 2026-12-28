#include <app/editor_menu.h>

#include <app/dialogs.h>
#include <logic/key_texts.h>

namespace desktop
{
bool EditorMenu::openList(std::string_view name, Rml::Element & button)
{
    if (name != "editor_more")
        return false;
    std::vector<MenuItem> items;
    for (const Action action : {Action("copy_settings"), Action("paste_settings"), Action("toggle_map"), Action("settings"), Action("open_manual")})
    {
        const ActionState state = m_shared.actions.state(action);
        items.push_back({.label = nameOf(action, m_shared.texts),
            .action = [this, action] { m_shared.actions.run(action); }, .is_chosen = state.is_on, .is_enabled = state.is_enabled});
    }
    m_shared.dialogs.showList(button, std::move(items));
    return true;
}
}
