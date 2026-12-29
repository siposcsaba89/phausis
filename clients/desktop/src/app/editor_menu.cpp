#include <app/editor_menu.h>

#include <app/dialogs.h>
#include <logic/key_texts.h>

namespace desktop
{
MenuItem menuItemOf(const Shared & shared, Action action, std::string label)
{
    const ActionState state = shared.actions.state(action);
    return {.label = std::move(label), .action = [&shared, action] { shared.actions.run(action); }, .is_chosen = state.is_on,
        .is_enabled = state.is_enabled};
}

bool EditorMenu::openList(std::string_view name, Rml::Element & button)
{
    if (name != "editor_more")
        return false;
    std::vector<MenuItem> items;
    for (const Action action : {Action("copy_settings"), Action("paste_settings"), Action("toggle_map"), Action("settings"), Action("open_manual")})
        items.push_back(menuItemOf(m_shared, action, nameOf(action, m_shared.texts)));
    m_shared.dialogs.showList(button, std::move(items));
    return true;
}
}
