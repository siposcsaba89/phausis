#include <gtest/gtest.h>
#include "logic/key_table.h"
#include "text_support.h"

using namespace desktop;

namespace
{
constexpr KeyPress CTRL_K{.key = 'k', .control = true};
constexpr KeyPress CTRL_Z{.key = 'z', .control = true};

std::string_view found(const KeyTable & keys, const KeyPress & press, Scope scope = Scope::Editor, bool typing = false)
{
    const std::optional<Action> action = keys.find(press, scope, typing);
    return action ? action->info().name : std::string_view();
}
}

TEST(Keys, AChangedKeyIsTakenFromTheOtherAction)
{
    KeyTable keys;
    const KeyTable::Keys key{*KeyTable::keyFor(CTRL_Z)};
    ASSERT_EQ(keys.usersOf(key, "export"), std::vector<Action>{"undo"});
    keys.set("export", key);
    EXPECT_EQ(found(keys, CTRL_Z), "export");
    EXPECT_EQ(found(keys, CTRL_Z, Scope::Gallery, true), "export");
    EXPECT_EQ(found(keys, {.key = 'e', .control = true}), "");
    EXPECT_TRUE(keys.keysOf("undo").empty());
    EXPECT_EQ(keys.usersOf(KeyTable::standardKeys("undo"), "undo"), std::vector<Action>{"export"});
    keys.set("undo", KeyTable::standardKeys("undo"));
    EXPECT_EQ(found(keys, CTRL_Z), "undo");
    EXPECT_FALSE(keys.isChanged("undo"));
    keys.resetAll();
    EXPECT_EQ(keys, KeyTable());
}

TEST(Keys, WorkOnlyInTheirPlace)
{
    KeyTable keys;
    EXPECT_TRUE(keys.usersOf({*KeyTable::keyFor({.key = 'j'})}, "toggle_info")->empty()) << "j belongs only to the editor";
    for (const Scope scope : {Scope::Large, Scope::SideBySide, Scope::Editor})
        EXPECT_EQ(found(keys, {.key = 'm'}, scope), "toggle_map");
    EXPECT_EQ(found(keys, {.key = 'm'}, Scope::Gallery), "");
    EXPECT_FALSE(keys.usersOf({*KeyTable::keyFor({.key = KeyPress::F10, .shift = true})}, "undo")) << "opens the menu";
    EXPECT_FALSE(KeyTable::keyFor({.key = KeyPress::Escape}));
    EXPECT_FALSE(KeyTable::keyFor({.key = KeyPress::Left, .control = true}));
    EXPECT_FALSE(KeyTable::keyFor({.key = 'q', .control = true, .alt = true})) << "AltGr writes characters";
    keys.set("undo", {*KeyTable::keyFor({.key = 'c', .control = true})});
    EXPECT_EQ(found(keys, {.key = 'c', .control = true}), "undo");
    EXPECT_EQ(found(keys, {.key = 'c', .control = true}, Scope::Editor, true), "") << "copies text";
}

TEST(Keys, AreSavedAndReadBack)
{
    KeyTable keys;
    keys.set("export", {*KeyTable::keyFor(CTRL_K)});
    keys.set("rename", {});
    keys.set("next", {*KeyTable::keyFor({.key = 0x151, .shift = true})});
    keys.set("select_all", {*KeyTable::keyFor({.key = KeyPress::Backspace, .shift = true})});
    const KeyTable::Entries entries = keys.entries();
    EXPECT_EQ(entries, (KeyTable::Entries{{"export", {"ctrl+k"}}, {"next", {"shift+\u0151"}}, {"rename", {}},
        {"select_all", {"shift+backspace"}}}));
    EXPECT_EQ(KeyTable(entries), keys);
}

TEST(Keys, BackspaceCanBeChangedAndStaysWithTextFields)
{
    KeyTable keys;
    constexpr KeyPress BACKSPACE{.key = KeyPress::Backspace};
    EXPECT_EQ(textOf(keys.keysOf("open_parent")), "Backspace");
    EXPECT_EQ(found(keys, BACKSPACE, Scope::Gallery), "open_parent");
    keys.set("toggle_info", {*KeyTable::keyFor(BACKSPACE)});
    EXPECT_EQ(found(keys, BACKSPACE, Scope::Gallery), "toggle_info");
    EXPECT_EQ(found(keys, BACKSPACE, Scope::Gallery, true), "");
}

TEST(Keys, SpaceOpensTheLargeViewAndCanBeTakenFromIt)
{
    constexpr KeyPress SPACE{.key = ' '};
    KeyTable keys;
    for (const Scope scope : {Scope::Gallery, Scope::Large})
        EXPECT_EQ(found(keys, SPACE, scope), "large_view");
    EXPECT_EQ(found(keys, SPACE), "");
    EXPECT_EQ(found(keys, SPACE, Scope::Gallery, true), "");
    EXPECT_EQ(found(keys, {.key = KeyPress::Left, .shift = true}, Scope::Large), "");
    EXPECT_EQ(found(keys, {.key = 'a', .control = true}, Scope::Large), "");
    EXPECT_EQ(keys.usersOf({*KeyTable::keyFor({.key = 'i'})}, "large_view"), std::vector<Action>{"toggle_info"});
    keys.set("large_view", {*KeyTable::keyFor(SPACE), *KeyTable::keyFor(CTRL_K)});
    EXPECT_EQ(keys.entries(), (KeyTable::Entries{{"large_view", {"space", "ctrl+k"}}}));
    EXPECT_EQ(KeyTable(keys.entries()), keys);
}

TEST(Keys, UnknownEntriesAreIgnoredAndKept)
{
    KeyTable::Entries file{{"fly", {"ctrl+k"}}, {"cancel", {"q"}}, {"export", {"no key"}}, {"redo", {"f5"}}};
    KeyTable keys(file);
    EXPECT_EQ(keys.entries(), (KeyTable::Entries{{"redo", {"f5"}}}));
    const KeyTable::Entries before = keys.entries();
    keys.set("redo", KeyTable::standardKeys("redo"));
    keys.set("undo", {*KeyTable::keyFor(CTRL_K)});
    applyChanges(before, keys.entries(), file);
    EXPECT_EQ(file, (KeyTable::Entries{{"fly", {"ctrl+k"}}, {"cancel", {"q"}}, {"export", {"no key"}}, {"undo", {"ctrl+k"}}}));
}

TEST(Keys, AreInTheTexts)
{
    KeyTable keys;
    Texts texts = textsIn("en");
    EXPECT_EQ(texts("topbar.open_tip"), "Open a folder (Ctrl+O)");
    keys.set("open_folder", {*KeyTable::keyFor(CTRL_K)});
    keys.set("unflag", {});
    putKeys(texts, keys);
    EXPECT_EQ(texts("topbar.open_tip"), "Open a folder (Ctrl+K)");
    EXPECT_EQ(texts("editor.reject_tip"), "Flag as rejected (X). “Remove flag” takes the flag away.");
}
