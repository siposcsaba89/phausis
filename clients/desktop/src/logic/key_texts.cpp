#include "logic/key_texts.h"

#include <format>
#include <utility>

namespace desktop
{
namespace
{
std::string textOfSpecial(uint32_t key)
{
    switch (key)
    {
    case KeyPress::Escape: return "Esc";
    case KeyPress::Return: return "Enter";
    case KeyPress::Left: return "\u2190";
    case KeyPress::Right: return "\u2192";
    case KeyPress::Up: return "\u2191";
    case KeyPress::Down: return "\u2193";
    case KeyPress::PageUp: return "Page Up";
    case KeyPress::PageDown: return "Page Down";
    case KeyPress::Home: return "Home";
    case KeyPress::End: return "End";
    case KeyPress::Menu: return "Menu";
    default: break;
    }
    std::string name(nameOfSpecialKey(key));
    if (!name.empty())
        name[0] = char(name[0] - 'a' + 'A');
    return name;
}

uint32_t upperCase(uint32_t character)
{
    if ((character >= 'a' && character <= 'z') || (character >= 0xE0 && character <= 0xFE && character != 0xF7) ||
        (character >= 0x430 && character <= 0x44F))
        return character - 0x20;
    if (character == 0x151 || character == 0x171) // the long Hungarian letters
        return character - 1;
    return character;
}
}

std::string textOf(const Key & key)
{
    const bool control = key.with == With::Control || key.with == With::ControlShift || key.with == With::ControlAnyShift;
    const bool shift = key.with == With::Shift || key.with == With::ControlShift;
    const std::string special = textOfSpecial(key.key);
    return std::string(control ? "Ctrl+" : "") + (shift ? "Shift+" : "") +
        (special.empty() ? textOfCharacter(upperCase(key.key)) : special);
}

std::string textOf(const KeyTable::Keys & keys)
{
    return keys.empty() ? std::string() : textOf(keys.front());
}

std::string nameOf(Action action, const Texts & texts)
{
    return texts("action_name." + std::string(action.info().name));
}

std::string textOfStarKeys(const KeyTable & keys)
{
    constexpr Action RATINGS[] = {"rate_0", "rate_1", "rate_2", "rate_3", "rate_4", "rate_5"};
    bool is_changed = false;
    std::string text;
    for (const Action action : RATINGS)
    {
        is_changed |= keys.isChanged(action);
        if (const std::string key = textOf(keys.keysOf(action)); !key.empty())
            text += (text.empty() ? "" : ", ") + key;
    }
    return is_changed ? text : "0\u20135";
}

void putKeys(Texts & texts, const KeyTable & keys)
{
    std::map<std::string, std::string, std::less<>> values;
    const auto add = [&](const std::string & name, const std::string & text, const std::string & otherwise) {
        values["hint." + name] = text.empty() ? text : std::format(" ({})", text);
        values["key." + name] = text.empty() ? otherwise : text;
    };
    for (size_t i = 0; i < Action::COUNT; ++i)
        if (const Action action = Action::at(i); KeyTable::canChange(action))
            add(std::string(action.info().name), textOf(keys.keysOf(action)),
                texts("format.quoted", {{"text", nameOf(action, texts)}}));
    add("stars", textOfStarKeys(keys), "");
    texts.setCommonValues(std::move(values));
}

void putMenuNames(Texts & texts)
{
    std::map<std::string, std::string, std::less<>> values;
    for (size_t i = 0; i < Action::COUNT; ++i)
        if (const Action action = Action::at(i); KeyTable::canChange(action))
        {
            const std::string name(action.info().name);
            values["hint." + name] = "";
            values["key." + name] = texts("touch.in_menu", {{"name", nameOf(action, texts)}});
        }
    for (const std::string kind : {"hint", "key"})
        values[kind + ".stars"] = "";
    texts.setCommonValues(std::move(values));
}
}
