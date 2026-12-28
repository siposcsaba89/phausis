#include <algorithm>
#include <gtest/gtest.h>
#include <layout_files.h>
#include <logic/actions.h>
#include <logic/window_content.h>

using namespace desktop;
namespace fs = std::filesystem;

namespace
{
using Names = std::set<std::string>;

const fs::path SOURCE = fs::path(DESKTOP_FOLDER) / "src";

/// The names of WindowContent in the expressions of RML.
Names valuesIn(const std::string & rml)
{
    Names expressions = findAll(rml, R"(\{\{([^}]*)\}\})");
    expressions.merge(findAll(rml, R"rx(data-(?!event|for|model)[\w-]+="([^"]*)")rx"));
    expressions.merge(findAll(rml, R"rx(data-for="\w+ : ([^"]*)")rx"));
    expressions.merge(findAll(rml, R"rx(data-event-\w+="\w+\(([^"]*)\)")rx"));
    const Names loop_variables = findAll(rml, R"rx(data-for="(\w+) :)rx");
    Names values;
    for (std::string expression : expressions)
    {
        for (const char * other : {"'[^']*'", R"(&amp;|\|\|)", R"(\|\s*\w+)", R"(\.\w+)"})
            expression = std::regex_replace(expression, std::regex(other), " ");
        for (const std::string & name : findAll(expression, R"(\b([a-z]\w*))"))
            if (!loop_variables.contains(name) && !name.starts_with("on_") && !name.starts_with("enabled_"))
                values.insert(name);
    }
    return values;
}

struct Shared
{
    const char * kind;
    Names all;
    Names used;
};

std::vector<Shared> sharedNames(const std::string & rml)
{
    const std::string ui = readText(SOURCE / "app/ui.cpp");
    Names actions;
    for (const ActionInfo & action : ACTIONS)
        actions.emplace(action.name);
    Names values = findAll(ui, R"rx(BindFunc\("(\w+)")rx");
    forEachField([&](const char * name, auto) { values.insert(name); });
    return {{"action", actions, findAll(rml, R"(act\('(\w+)'\))")},
            {"value", values, valuesIn(rml)},
            {"event", findAll(ui, R"rx(\bbind\("(\w+)")rx"), findAll(rml, R"rx(data-event-\w+="(\w+))rx")}};
}
}

TEST(UiFiles, OfferEverythingOrSayWhyNot)
{
    for (const Layout & layout : LAYOUTS)
    {
        SCOPED_TRACE(layout.name);
        const std::string rml = readLayout(layout);
        Names left_out, known;
        for (const std::span<const LeftOut> list : {std::span<const LeftOut>(LEFT_OUT_EVERYWHERE), layout.left_out})
            for (const LeftOut & one : list)
            {
                EXPECT_TRUE(left_out.emplace(one.name).second) << one.name << " is left out twice";
                EXPECT_FALSE(one.reason.empty()) << one.name;
            }
        for (const Shared & shared : sharedNames(rml))
        {
            for (const std::string & name : shared.used)
                EXPECT_TRUE(shared.all.contains(name)) << "there is no " << shared.kind << " " << name;
            for (const std::string & name : shared.all)
                EXPECT_NE(shared.used.contains(name), left_out.contains(name)) << "the " << shared.kind << " " << name
                    << (left_out.contains(name) ? " is offered and left out" : " has no place in the layout and no reason in logic/layout.h");
            known.insert(shared.all.begin(), shared.all.end());
        }
        for (const std::string & name : left_out)
            EXPECT_TRUE(known.contains(name)) << name << " is left out but does not exist";
        for (const std::string & action : findAll(rml, R"(\b(?:on|enabled)_(\w+))"))
            EXPECT_TRUE(Action::find(action)) << action;
    }
}

TEST(UiFiles, HaveTheElementsThatCodeUses)
{
    Names listed;
    for (const std::string selector : ELEMENTS)
        listed.merge(findAll(selector, R"(#([\w-]+))"));
    for (const Layout & layout : LAYOUTS)
    {
        SCOPED_TRACE(layout.name);
        const Names ids = findAll(readLayout(layout), R"rx(\bid="([^"]+)")rx");
        for (const std::string & id : listed)
            EXPECT_TRUE(ids.contains(id)) << id;
    }
    for (const fs::directory_entry & file : fs::directory_iterator(SOURCE / "app"))
        if (file.path().filename() != "dialogs.cpp") // has a document of its own
            for (const std::string & id : findAll(readText(file.path()), R"rx((?:GetElementById\(|GetId\(\) == )"([^"]+)")rx"))
                EXPECT_TRUE(listed.contains(id)) << file.path().filename() << " uses " << id << ", which is not in ELEMENTS";
}

TEST(Layouts, OnlyFewFilesAskForThem)
{
    const Names allowed{"application.cpp", "layout.cpp", "start.cpp", "ui.cpp"};
    for (const fs::directory_entry & file : fs::recursive_directory_iterator(SOURCE))
        if (file.is_regular_file() && readText(file.path()).contains("logic/layout.h"))
            EXPECT_TRUE(allowed.contains(file.path().filename().string())) << file.path();
}

TEST(Layouts, TheChoiceGoesBeforeTheDevice)
{
    const Layout both[] = {{.name = "computer"}, {.name = "tablet", .for_touch = true}};
    const Device computer, tablet{.is_touch = true};
    EXPECT_EQ(layoutFor(AUTOMATIC_LAYOUT, computer, both).name, "computer");
    EXPECT_EQ(layoutFor(AUTOMATIC_LAYOUT, tablet, both).name, "tablet");
    EXPECT_EQ(layoutFor("computer", tablet, both).name, "computer");
    EXPECT_EQ(layoutFor("tablet", computer, both).name, "tablet");
    EXPECT_EQ(layoutFor("phone", tablet, both).name, "tablet");
    EXPECT_EQ(layoutFor(AUTOMATIC_LAYOUT, tablet).name, "touch");
    EXPECT_EQ(layoutFor(AUTOMATIC_LAYOUT, computer).name, "computer");
    EXPECT_TRUE(isLayoutChoice("tablet", both));
    EXPECT_FALSE(isLayoutChoice("phone", both));
}
