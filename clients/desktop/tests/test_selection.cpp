#include <gtest/gtest.h>
#include <logic/key_commands.h>
#include <logic/messages.h>
#include <logic/photo_selection.h>
#include "text_support.h"

using namespace desktop;

namespace
{
std::vector<int> selected(const PhotoSelection & selection)
{
    std::vector<int> photos;
    for (int photo = 0; photo < 10; ++photo)
        if (selection.contains(photo))
            photos.push_back(photo);
    EXPECT_EQ(selection.count(), photos.size());
    EXPECT_EQ(selection.current() >= 0, !photos.empty());
    return photos;
}

const std::vector<int> SHOWN{4, 2, 0, 3, 1};
using Photos = std::vector<int>;
}

TEST(Selection, CtrlAddsAndRemoves)
{
    PhotoSelection selection;
    selection.toggle(2, SHOWN);
    selection.toggle(3, SHOWN);
    selection.toggle(1, SHOWN);
    EXPECT_EQ(selected(selection), (Photos{1, 2, 3}));
    EXPECT_EQ(selection.current(), 1);
    selection.toggle(1, SHOWN);
    EXPECT_EQ(selection.current(), 3);
    selection.toggle(2, SHOWN);
    EXPECT_EQ(selected(selection), Photos{3});
    selection.toggle(3, SHOWN);
    EXPECT_EQ(selected(selection), Photos{});
}

TEST(Selection, ShiftSelectsFromTheLastChosenPhoto)
{
    PhotoSelection selection;
    selection.choose(2);
    selection.extendTo(3, SHOWN, false);
    EXPECT_EQ(selected(selection), (Photos{0, 2, 3}));
    selection.extendTo(4, SHOWN, false);
    EXPECT_EQ(selected(selection), (Photos{2, 4}));
    EXPECT_EQ(selection.current(), 4);
    selection.toggle(3, SHOWN);
    selection.extendTo(1, SHOWN, true);
    EXPECT_EQ(selected(selection), (Photos{1, 2, 3, 4}));
    selection.extendTo(3, SHOWN, false);
    EXPECT_EQ(selected(selection), Photos{3});
}

TEST(Selection, OpeningOneOfThemKeepsTheOthers)
{
    PhotoSelection selection;
    selection.chooseAll({4, 2, 0});
    EXPECT_EQ(selection.current(), 4);
    selection.visit(2);
    EXPECT_EQ(selected(selection), (Photos{0, 2, 4}));
    selection.visit(1);
    EXPECT_EQ(selected(selection), Photos{1});
}

TEST(Selection, HiddenAndRemovedPhotosLeave)
{
    PhotoSelection selection;
    selection.choose(2);
    selection.keep({4, 3});
    EXPECT_EQ(selected(selection), Photos{2});
    selection.toggle(3, {4, 3});
    EXPECT_EQ(selected(selection), Photos{3});

    selection.chooseAll(SHOWN);
    selection.keep({4, 2, 0});
    EXPECT_EQ(selected(selection), (Photos{0, 2, 4}));
    EXPECT_EQ(selection.current(), 4);
    selection.remove([](int photo) { return photo == 4; }, {4, 2, 0, 1});
    EXPECT_EQ(selected(selection), (Photos{0, 2}));
    EXPECT_EQ(selection.current(), 2);
    selection.remove([](int photo) { return photo != 1; }, {2, 0, 1});
    EXPECT_EQ(selected(selection), Photos{1});
}

TEST(SelectionKeys, BelongToTheTextFieldWhileTyping)
{
    EXPECT_EQ(keyCommand({.key = 'v', .control = true}, false), KeyCommand::PasteSettings);
    EXPECT_EQ(keyCommand({.key = 'v', .control = true, .shift = true}, false), KeyCommand::ChooseSettings);
    for (const uint32_t key : {uint32_t('a'), uint32_t('c'), uint32_t('v')})
        EXPECT_EQ(keyCommand({.key = key, .control = true}, true), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = KeyPress::Down, .shift = true}, false), KeyCommand::SelectDown);
    EXPECT_EQ(keyCommand({.key = KeyPress::Down, .shift = true}, true), KeyCommand::None);
}

TEST(ChangeMessages, SayWhatWasLeftOut)
{
    core::Job job{.kind = core::JobKind::Change};
    job.items.push_back({{"a.CR2"}, core::JobResult{.changed = true}});
    job.items.push_back({{"b.CR2"}, core::JobResult{.changed = false, .skipped = {model::ParamId::profile}}});
    job.items.push_back({{"c.CR2"}, std::unexpected(model::Error{model::ErrorCode::Corrupt, ""})});
    job.items.push_back({{"d.CR2"}, std::unexpected(model::Error{model::ErrorCode::Cancelled, ""})});
    EXPECT_EQ(describeChange(job, "settings.pasted")(ENGLISH), "The settings were pasted to 2 photos. Ctrl+Z takes them back. "
        "The profile was not pasted to b.CR2, because it does not fit its camera. c.CR2 could not be changed. The file is "
        "damaged or not complete.");
    job.items = {{{"a.CR2"}, core::JobResult{.changed = true}}, {{"b.CR2"}, core::JobResult()}};
    EXPECT_FALSE(describeChange(job, ""));
    job.kind = core::JobKind::UndoGroup;
    EXPECT_EQ(describeChange(job, "settings.undone")(ENGLISH), "The change of a.CR2 was undone. Ctrl+Y repeats it. b.CR2 was "
        "changed since then and stays as it is.");
    const model::Error only_shown{model::ErrorCode::Unsupported, ""};
    job.kind = core::JobKind::Change;
    job.items = {{{"a.CR2"}, core::JobResult{.changed = true}}, {{"b.JPG"}, std::unexpected(only_shown)}};
    EXPECT_EQ(describeChange(job, "settings.pasted")(ENGLISH), "The settings were pasted to a.CR2. Ctrl+Z takes them back. "
        "b.JPG is a JPEG and was left out.");
    job.items.erase(job.items.begin());
    EXPECT_EQ(describeChange(job, "settings.pasted")(ENGLISH), "b.JPG is a JPEG and was left out.");
}
