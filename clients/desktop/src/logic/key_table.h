#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/actions.h"

namespace desktop
{
/// The keys of all actions: the standard ones, or those that the user has chosen.
class KeyTable
{
public:
    using Keys = std::vector<Key>;
    /// As in the settings file: only the actions with changed keys, which are written like ctrl+shift+z.
    using Entries = std::map<std::string, std::vector<std::string>>;

    KeyTable();
    /// Entries that cannot be used leave the standard keys.
    explicit KeyTable(const Entries & entries);

    std::optional<Action> find(const KeyPress & press, Scope scope, bool typing) const;
    const Keys & keysOf(Action action) const { return m_keys[action.index()]; }
    bool isChanged(Action action) const;
    /// The actions that would lose a key when this one gets these. Empty when a key belongs to an action that keeps its keys.
    std::optional<std::vector<Action>> usersOf(const Keys & keys, Action action) const;
    /// Takes the keys away from the others.
    void set(Action action, const Keys & keys);
    void resetAll();
    Entries entries() const;
    bool operator==(const KeyTable &) const = default;

    static Keys standardKeys(Action action);
    static bool canChange(Action action) { return action.info().area != Area::None; }
    /// Nothing for keys that dialogs, lists and text fields need.
    static std::optional<Key> keyFor(const KeyPress & press);
private:
    std::array<Keys, Action::COUNT> m_keys;
};

/// Brings the changes into other entries, and leaves the rest there as it is.
void applyChanges(const KeyTable::Entries & before, const KeyTable::Entries & after, KeyTable::Entries & entries);
/// Of the keys that are no characters, such as delete.
std::string_view nameOfSpecialKey(uint32_t key);
/// UTF-8.
std::string textOfCharacter(uint32_t character);
}
