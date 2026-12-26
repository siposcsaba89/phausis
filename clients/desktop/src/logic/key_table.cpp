#include "logic/key_table.h"

#include <algorithm>
#include <utility>

namespace desktop
{
namespace
{
constexpr std::pair<uint32_t, std::string_view> SPECIAL_KEYS[] = {{KeyPress::F1, "f1"}, {KeyPress::F2, "f2"},
    {KeyPress::F3, "f3"}, {KeyPress::F4, "f4"}, {KeyPress::F5, "f5"}, {KeyPress::F6, "f6"}, {KeyPress::F7, "f7"},
    {KeyPress::F8, "f8"}, {KeyPress::F9, "f9"}, {KeyPress::F10, "f10"}, {KeyPress::F11, "f11"}, {KeyPress::F12, "f12"},
    {KeyPress::Delete, "delete"}, {KeyPress::Backspace, "backspace"}};
constexpr std::string_view CONTROL = "ctrl+";
constexpr std::string_view SHIFT = "shift+";

bool isFunctionKey(uint32_t key)
{
    return key != KeyPress::Delete && key != KeyPress::Backspace && !nameOfSpecialKey(key).empty();
}

/// One bit for each of: nothing, Shift, Ctrl, Ctrl+Shift.
int heldWith(With with)
{
    switch (with)
    {
    case With::Nothing: return 1;
    case With::Shift: return 2;
    case With::Control: return 4;
    case With::ControlShift: return 8;
    case With::ControlAnyShift: return 12;
    case With::Anything: break;
    }
    return 15;
}

bool overlaps(const Key & one, const Key & other)
{
    return one.key == other.key && (heldWith(one.with) & heldWith(other.with)) != 0;
}

bool overlaps(Scope one, Scope other)
{
    return one == other || one == Scope::Everywhere || other == Scope::Everywhere;
}

std::string nameOf(const Key & key)
{
    const int held = heldWith(key.with);
    std::string name;
    if (held & 12)
        name += CONTROL;
    if (held == 2 || held == 8)
        name += SHIFT;
    const std::string_view special = nameOfSpecialKey(key.key);
    return name + (special.empty() ? textOfCharacter(key.key) : std::string(special));
}

uint32_t characterOf(std::string_view text)
{
    if (text.size() == 1)
        return uint8_t(text[0]) < 0x80 ? uint8_t(text[0]) : 0;
    if (text.size() == 2 && (text[0] & 0xE0) == 0xC0)
        return uint32_t(text[0] & 0x1F) << 6 | uint32_t(text[1] & 0x3F);
    if (text.size() == 3 && (text[0] & 0xF0) == 0xE0)
        return uint32_t(text[0] & 0x0F) << 12 | uint32_t(text[1] & 0x3F) << 6 | uint32_t(text[2] & 0x3F);
    return 0;
}

std::optional<Key> findKey(std::string_view name)
{
    KeyPress press;
    if (name.starts_with(CONTROL))
    {
        press.control = true;
        name.remove_prefix(CONTROL.size());
    }
    if (name.starts_with(SHIFT))
    {
        press.shift = true;
        name.remove_prefix(SHIFT.size());
    }
    const auto special = std::ranges::find(SPECIAL_KEYS, name, &std::pair<uint32_t, std::string_view>::second);
    press.key = special != std::end(SPECIAL_KEYS) ? special->first : characterOf(name);
    return KeyTable::keyFor(press);
}

/// Text fields need the others.
bool worksWhileTyping(const KeyPress & press)
{
    return isFunctionKey(press.key) || (press.control && !std::u32string_view(U"acvx").contains(char32_t(press.key)));
}
}

std::string_view nameOfSpecialKey(uint32_t key)
{
    const auto found = std::ranges::find(SPECIAL_KEYS, key, &std::pair<uint32_t, std::string_view>::first);
    return found == std::end(SPECIAL_KEYS) ? std::string_view() : found->second;
}

std::string textOfCharacter(uint32_t character)
{
    if (character < 0x80)
        return std::string(1, char(character));
    if (character < 0x800)
        return {char(0xC0 | character >> 6), char(0x80 | (character & 0x3F))};
    return {char(0xE0 | character >> 12), char(0x80 | (character >> 6 & 0x3F)), char(0x80 | (character & 0x3F))};
}

void applyChanges(const KeyTable::Entries & before, const KeyTable::Entries & after, KeyTable::Entries & entries)
{
    for (const auto & [action, keys] : before)
        if (!after.contains(action))
            entries.erase(action);
    for (const auto & [action, keys] : after)
        if (const auto old = before.find(action); old == before.end() || old->second != keys)
            entries[action] = keys;
}

KeyTable::KeyTable()
{
    resetAll();
}

KeyTable::KeyTable(const Entries & entries) : KeyTable()
{
    for (const auto & [name, names] : entries)
    {
        const std::optional<Action> action = Action::find(name);
        if (!action || !canChange(*action))
            continue;
        Keys keys;
        for (const std::string & key : names)
            if (const std::optional<Key> found = findKey(key))
                keys.push_back(*found);
        if (keys.size() == names.size() && usersOf(keys, *action))
            m_keys[action->index()] = std::move(keys);
    }
}

std::optional<Action> KeyTable::find(const KeyPress & press, Scope scope, bool typing) const
{
    std::optional<Action> found;
    for (size_t i = 0; i < Action::COUNT; ++i)
    {
        const Action action = Action::at(i);
        const ActionInfo & info = action.info();
        if ((info.scope != Scope::Everywhere && info.scope != scope) || (typing && !info.while_typing) ||
            std::ranges::none_of(m_keys[i], [&](const Key & key) { return fits(key, press); }))
            continue;
        if (!isChanged(action))
            found = found.value_or(action);
        else if (!typing || worksWhileTyping(press))
            return action;
    }
    return found;
}

bool KeyTable::isChanged(Action action) const
{
    return m_keys[action.index()] != standardKeys(action);
}

std::optional<std::vector<Action>> KeyTable::usersOf(const Keys & keys, Action action) const
{
    std::vector<Action> users;
    for (size_t i = 0; i < Action::COUNT; ++i)
    {
        const Action other = Action::at(i);
        if (other == action || !overlaps(other.info().scope, action.info().scope) ||
            std::ranges::none_of(m_keys[i], [&](const Key & used) {
                return std::ranges::any_of(keys, [&](const Key & key) { return overlaps(key, used); });
            }))
            continue;
        if (!canChange(other))
            return std::nullopt;
        users.push_back(other);
    }
    return users;
}

void KeyTable::set(Action action, const Keys & keys)
{
    for (const Action user : usersOf(keys, action).value_or(std::vector<Action>()))
        std::erase_if(m_keys[user.index()], [&](const Key & used) {
            return std::ranges::any_of(keys, [&](const Key & key) { return overlaps(key, used); });
        });
    m_keys[action.index()] = keys;
}

void KeyTable::resetAll()
{
    for (size_t i = 0; i < Action::COUNT; ++i)
        m_keys[i] = standardKeys(Action::at(i));
}

KeyTable::Entries KeyTable::entries() const
{
    Entries entries;
    for (size_t i = 0; i < Action::COUNT; ++i)
        if (const Action action = Action::at(i); isChanged(action))
        {
            std::vector<std::string> & names = entries[std::string(action.info().name)];
            for (const Key & key : m_keys[i])
                names.push_back(nameOf(key));
        }
    return entries;
}

KeyTable::Keys KeyTable::standardKeys(Action action)
{
    Keys keys;
    for (const Key & key : {action.info().key, action.info().other_key})
        if (key.key != 0)
            keys.push_back(key);
    return keys;
}

std::optional<Key> KeyTable::keyFor(const KeyPress & press)
{
    const bool is_character = press.key > ' ' && press.key < 0x10000 && press.key != 0x7F;
    if (press.alt || (!is_character && nameOfSpecialKey(press.key).empty()))
        return std::nullopt;
    return Key{press.key, press.control ? (press.shift ? With::ControlShift : With::Control) :
        press.shift ? With::Shift : With::Nothing};
}
}
