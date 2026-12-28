#include <fstream>
#include <regex>
#include <set>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <core/action.h>
#include <core/param_list.h>
#include "text_support.h"

using namespace desktop;
namespace fs = std::filesystem;

namespace
{
using Table = std::map<std::string, std::string>;

const fs::path FOLDER(DESKTOP_FOLDER);

std::string read(const fs::path & file)
{
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

Table tableOf(const std::string & language)
{
    return nlohmann::json::parse(read(FOLDER / "ui" / "texts" / (language + ".json"))).get<Table>();
}

std::set<std::string> findAll(const std::string & text, const std::string & pattern)
{
    const std::regex regex(pattern);
    std::set<std::string> found;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), regex); it != std::sregex_iterator(); ++it)
        found.insert((*it)[1]);
    return found;
}

std::set<std::string> usedKeys()
{
    std::set<std::string> keys = findAll(read(FOLDER / "ui" / "main.rml"), R"(\[\[([^\]]*)\]\])");
    keys.merge(findAll(read(FOLDER / "ui" / "section.rml"), R"rx('([^']*)' \| text)rx"));
    for (const char * folder : {"src/app", "src/logic", "../android/src"})
        for (const fs::directory_entry & file : fs::directory_iterator(FOLDER / folder))
            keys.merge(findAll(read(file.path()), R"rx("([a-z_]+(?:\.[a-z0-9_]+)+)")rx"));
    for (const char * selector : {"icon.kind", "input.value"})
        keys.erase(selector);
    for (int month = 1; month <= 12; ++month)
        keys.insert("month." + std::to_string(month));
    for (int day = 1; day <= 7; ++day)
        keys.insert("weekday." + std::to_string(day));
    for (const core::ParamInfo & info : core::paramList())
    {
        keys.insert("setting." + std::string(info.name));
        if (const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits))
            for (const std::string_view name : *names)
                if (name.find_first_not_of("0123456789") != std::string_view::npos)
                    keys.insert("choice." + std::string(info.name) + "." + std::string(name));
    }
    for (size_t i = 0; i < Action::COUNT; ++i)
        if (KeyTable::canChange(Action::at(i)))
            keys.insert("action_name." + std::string(Action::at(i).info().name));
    for (int i = 0; i <= int(core::Operation::ExternalChange); ++i)
        keys.insert("action." + core::nameOf(core::Operation(i)));
    return keys;
}

/// Without the form for a count.
std::string baseOf(const std::string & key)
{
    return std::regex_replace(key, std::regex(R"(\.(one|other)$)"), "");
}

std::string utf8(const char8_t * text)
{
    return reinterpret_cast<const char *>(text);
}
}

TEST(TextFiles, HaveEveryTextOnceAndNoOther)
{
    const Table english = tableOf("en");
    const std::set<std::string> used = usedKeys();
    std::set<std::string> known;
    for (const auto & [key, text] : english)
    {
        known.insert(baseOf(key));
        for (const std::string & action : findAll(text, R"(\{(?:hint|key)\.(\w+)\})"))
            EXPECT_TRUE(action == "stars" || (Action::find(action) && KeyTable::canChange(*Action::find(action)))) << key;
        EXPECT_TRUE(used.contains(baseOf(key))) << key << " is not used";
    }
    for (const std::string & key : used)
        EXPECT_TRUE(known.contains(key)) << key << " is missing";

    for (const Language & language : ENGLISH.languages())
    {
        const Table other = tableOf(language.code);
        std::set<std::string> translated;
        for (const auto & [key, text] : other)
        {
            translated.insert(baseOf(key));
            const auto original = english.contains(key) ? english.find(key) : english.find(baseOf(key) + ".other");
            ASSERT_NE(original, english.end()) << language.code << " has the unknown text " << key;
            const std::string places = R"(\{([\w.]+)\})";
            EXPECT_EQ(findAll(text, places), findAll(original->second, places)) << language.code << ": " << key;
        }
        for (const std::string & key : known)
            EXPECT_TRUE(translated.contains(key)) << language.code << " has no " << key;
    }
}

TEST(Texts, NumbersDatesAndCounts)
{
    const Texts hungarian = textsIn("hu");
    const auto time = std::chrono::local_days(std::chrono::year(2026) / 3 / 5) + std::chrono::minutes(9 * 60 + 7);
    EXPECT_EQ(ENGLISH.number(1.25, 2, true), "+1.25");
    EXPECT_EQ(hungarian.number(1.25, 2, true), "+1,25");
    EXPECT_EQ(ENGLISH.count(1234567), "1,234,567");
    EXPECT_EQ(hungarian.count(1234), "1234");
    EXPECT_EQ(hungarian.count(12345), utf8(u8"12\u00A0345"));
    EXPECT_EQ(ENGLISH.date(time), "5 Mar 2026, 09:07");
    EXPECT_EQ(hungarian.date(time), utf8(u8"2026. m\u00E1rc. 5. 09:07"));
    EXPECT_EQ(ENGLISH.counted("gallery.count", 1), "1 photo");
    EXPECT_EQ(ENGLISH.counted("gallery.count", 0), "0 photos");
    EXPECT_EQ(hungarian.counted("gallery.count", 1), utf8(u8"1 fot\u00F3"));
    EXPECT_EQ(ENGLISH.counted("gallery.found", 12, {{"shown", "{count}"}}), "{count} of 12 photos");
    EXPECT_EQ(ENGLISH.translateRml("<p a=\"[[topbar.open]]\">{{x}}[[no.key]]</p>"), "<p a=\"Open\">{{x}}no.key</p>");
    EXPECT_EQ(ENGLISH.bestOf({"de", "hu-HU", "en"}), "hu");
    EXPECT_EQ(ENGLISH.bestOf({"", "de"}), "en");
}
