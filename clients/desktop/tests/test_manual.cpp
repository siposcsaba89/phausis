#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <gtest/gtest.h>
#include "logic/key_texts.h"

using namespace desktop;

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
