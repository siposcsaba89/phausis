#include "logic/actions.h"

#include <utility>

namespace desktop
{
namespace
{
bool fits(const Key & key, const KeyPress & press)
{
    if (key.key == 0 || key.key != press.key)
        return false;
    if (key.with == With::Anything)
        return true;
    if (press.alt) // AltGr arrives as Ctrl+Alt and writes characters
        return false;
    switch (key.with)
    {
    case With::Nothing: return !press.control && !press.shift;
    case With::Shift: return !press.control && press.shift;
    case With::Control: return press.control && !press.shift;
    case With::ControlShift: return press.control && press.shift;
    case With::ControlAnyShift: return press.control;
    case With::Anything: break;
    }
    return true;
}
}

std::optional<Action> Action::find(std::string_view name)
{
    const size_t index = indexOf(name);
    return index < std::size(ACTIONS) ? std::optional(Action(index)) : std::nullopt;
}

std::optional<Action> Action::find(const KeyPress & press, Scope scope, bool typing)
{
    for (size_t i = 0; i < std::size(ACTIONS); ++i)
    {
        const ActionInfo & info = ACTIONS[i];
        if ((info.scope == Scope::Everywhere || info.scope == scope) && (info.while_typing || !typing) &&
            (fits(info.key, press) || fits(info.other_key, press)))
            return Action(i);
    }
    return std::nullopt;
}

void Actions::add(Action action, Behaviour behaviour)
{
    m_behaviours[action.index()] = std::move(behaviour);
}

void Actions::run(Action action) const
{
    if (const auto & run = m_behaviours[action.index()].run)
        run();
}

ActionStates Actions::states() const
{
    ActionStates states;
    for (size_t i = 0; i < states.size(); ++i)
    {
        const Behaviour & behaviour = m_behaviours[i];
        states[i] = {behaviour.is_on && behaviour.is_on(), !behaviour.is_enabled || behaviour.is_enabled()};
    }
    return states;
}

std::vector<std::string_view> Actions::missing() const
{
    std::vector<std::string_view> names;
    for (size_t i = 0; i < m_behaviours.size(); ++i)
        if (!m_behaviours[i].run)
            names.push_back(ACTIONS[i].name);
    return names;
}
}
