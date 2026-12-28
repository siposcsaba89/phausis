#include <app/layout_tasks.h>

#include <algorithm>
#include <utility>
#include <logic/messages.h>

namespace desktop
{
LayoutTasks::LayoutTasks(const Shared & shared, std::vector<Choice> all, std::string choice) :
    m_shared(shared), m_all(std::move(all)), m_choice(std::move(choice)), m_usable(m_choice)
{
}

std::vector<DialogField> LayoutTasks::settings(const Texts & texts)
{
    return {{.label = texts("layout.title"),
        .note = texts("layout.note"),
        .choice = texts(std::ranges::find(m_all, m_choice, &Choice::name)->text),
        .list = [this] { return choices(); }}};
}

std::vector<MenuItem> LayoutTasks::choices()
{
    std::vector<MenuItem> items;
    for (const auto & [name, text] : m_all)
        items.push_back({.label = m_shared.texts(text), .action = [this, name] { choose(name); }, .is_chosen = name == m_choice});
    return items;
}

void LayoutTasks::choose(const std::string & name)
{
    if (name == m_choice)
        return;
    m_choice = name;
    m_shared.reload_window();
}

void LayoutTasks::loaded(bool is_usable)
{
    if (m_choice == m_usable)
        return;
    if (is_usable)
    {
        m_usable = m_choice;
        m_shared.settings.change([name = m_choice](common::Settings & settings) { settings.layout = name; });
    }
    else
    {
        m_choice = m_usable;
        m_shared.tell(simple("notice.layout_not_loaded"));
    }
}
}
