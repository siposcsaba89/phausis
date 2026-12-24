#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <gtest/gtest.h>
#include "logic/actions.h"

using namespace desktop;

namespace
{
std::string textOf(uint32_t key)
{
    static const std::map<uint32_t, std::string> SPECIAL{{KeyPress::Escape, "Esc"}, {KeyPress::Return, "Enter"},
        {KeyPress::F1, "F1"}, {KeyPress::F2, "F2"}, {KeyPress::F10, "F10"}, {KeyPress::F11, "F11"}, {KeyPress::Left, "←"},
        {KeyPress::Right, "→"}, {KeyPress::Up, "↑"}, {KeyPress::Down, "↓"}, {KeyPress::PageUp, "Page Up"},
        {KeyPress::PageDown, "Page Down"}, {KeyPress::Home, "Home"}, {KeyPress::End, "End"}, {KeyPress::Menu, "Menu"},
        {KeyPress::Delete, "Delete"}};
    const auto found = SPECIAL.find(key);
    return found != SPECIAL.end() ? found->second : std::string(1, char(std::toupper(int(key))));
}

std::string textOf(const Key & key)
{
    const bool control = key.with == With::Control || key.with == With::ControlShift || key.with == With::ControlAnyShift;
    const bool shift = key.with == With::Shift || key.with == With::ControlShift;
    return std::string(control ? "Ctrl+" : "") + (shift ? "Shift+" : "") + textOf(key.key);
}
}

TEST(Manual, HasEveryKeyOnce)
{
    for (const char * language : {"en", "hu"})
    {
        std::ifstream file(std::string(DESKTOP_FOLDER) + "/../../manual/" + language + ".html", std::ios::binary);
        const std::string page(std::istreambuf_iterator<char>(file), {});
        std::set<std::string> known;
        const std::regex row(R"rx(<tr data-actions="([^"]*)">([\s\S]*?)</tr>)rx"), kbd("<kbd>([^<]*)</kbd>");
        for (std::sregex_iterator it(page.begin(), page.end(), row), end; it != end; ++it)
        {
            std::set<std::string> expected, written;
            std::istringstream names((*it)[1]);
            for (std::string name; names >> name;)
            {
                const auto action = Action::find(name);
                ASSERT_TRUE(action) << name;
                EXPECT_TRUE(known.insert(name).second) << name << " is there twice";
                for (const Key & key : {action->info().key, action->info().other_key})
                    if (key.key)
                        expected.insert(textOf(key));
            }
            const std::string cells = (*it)[2];
            for (std::sregex_iterator key(cells.begin(), cells.end(), kbd); key != end; ++key)
                written.insert((*key)[1]);
            EXPECT_EQ(written, expected) << language << ": " << (*it)[1];
        }
        for (const ActionInfo & action : ACTIONS)
            EXPECT_TRUE(!action.key.key || known.contains(std::string(action.name))) << language << " has no " << action.name;
    }
}
