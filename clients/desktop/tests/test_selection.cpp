#include <gtest/gtest.h>
#include <logic/photo_selection.h>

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

TEST(Selection, AFrameReplacesOrAdds)
{
    PhotoSelection before;
    before.choose(2);
    before.add(3);
    PhotoSelection selection = before;
    selection.chooseThese({0, 1}, false);
    EXPECT_EQ(selected(selection), (Photos{0, 1}));
    EXPECT_EQ(selection.current(), 0);
    selection.chooseThese({}, false);
    EXPECT_EQ(selected(selection), Photos{});
    selection = before;
    selection.chooseThese({3, 4}, true);
    EXPECT_EQ(selected(selection), (Photos{2, 3, 4}));
    EXPECT_EQ(selection.current(), 2);
    selection = before;
    selection.chooseThese({}, true);
    EXPECT_EQ(selection.count(), 2u);
}

TEST(Selection, ARangeCanBeAddedAndStartsWithItsFirstPhoto)
{
    PhotoSelection selection;
    selection.choose(1);
    selection.chooseRange(2, 3, SHOWN, false);
    EXPECT_EQ(selected(selection), (Photos{0, 2, 3}));
    EXPECT_EQ(selection.current(), 2);
    selection.chooseRange(4, 4, SHOWN, true);
    EXPECT_EQ(selected(selection), (Photos{0, 2, 3, 4}));
    EXPECT_EQ(selection.current(), 4);
    selection.chooseRange(1, 1, SHOWN, false);
    EXPECT_EQ(selected(selection), Photos{1});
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

TEST(Selection, AnotherPhotoCanTakeThePlaceOfOne)
{
    PhotoSelection selection;
    selection.choose(1);
    selection.replace(1, 2);
    EXPECT_EQ(selection.current(), 2);
    EXPECT_EQ(selection.count(), 1u);
    selection.add(3);
    selection.add(4);
    selection.visit(3);
    selection.replace(3, 2);
    EXPECT_EQ(selection.current(), 2);
    EXPECT_EQ(selection.count(), 2u);
    selection.replace(4, 2);
    EXPECT_EQ(selection.count(), 1u);
    EXPECT_FALSE(selection.contains(3) || selection.contains(4));
}
