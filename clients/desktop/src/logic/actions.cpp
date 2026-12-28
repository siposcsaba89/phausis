#include "logic/actions.h"

#include <utility>

namespace desktop
{
namespace
{
constexpr int GRID = 1, LARGE = 2, BESIDE = 4, EDITOR = 8;

int placesOf(Scope scope)
{
    switch (scope)
    {
    case Scope::Gallery: return GRID;
    case Scope::Large: return LARGE;
    case Scope::GalleryAndLarge: return GRID | LARGE;
    case Scope::SideBySide: return BESIDE;
    case Scope::WholeGallery: return GRID | LARGE | BESIDE;
    case Scope::Editor: return EDITOR;
    case Scope::OnePhoto: return LARGE | BESIDE | EDITOR;
    case Scope::Everywhere: break;
    }
    return GRID | LARGE | BESIDE | EDITOR;
}
}

bool overlaps(Scope one, Scope other)
{
    return (placesOf(one) & placesOf(other)) != 0;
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
