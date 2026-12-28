#include "logic/actions.h"

#include <utility>

namespace desktop
{
bool overlaps(Scope one, Scope other)
{
    const auto is_part = [](Scope place, Scope whole) {
        return (whole == Scope::GalleryAndLarge && (place == Scope::Gallery || place == Scope::Large)) ||
            (whole == Scope::WholeGallery && (place == Scope::Gallery || place == Scope::Large || place == Scope::GalleryAndLarge ||
                place == Scope::SideBySide));
    };
    return one == other || one == Scope::Everywhere || other == Scope::Everywhere || is_part(one, other) || is_part(other, one);
}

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

std::optional<Action> Action::find(std::string_view name)
{
    const size_t index = indexOf(name);
    return index < std::size(ACTIONS) ? std::optional(Action(index)) : std::nullopt;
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

ActionState Actions::state(Action action) const
{
    const Behaviour & behaviour = m_behaviours[action.index()];
    return {behaviour.is_on && behaviour.is_on(), !behaviour.is_enabled || behaviour.is_enabled()};
}

ActionStates Actions::states() const
{
    ActionStates states;
    for (size_t i = 0; i < states.size(); ++i)
        states[i] = state(Action::at(i));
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
