#include <gtest/gtest.h>
#include <logic/key_table.h>
#include <logic/linked_views.h>
#include <logic/side_by_side.h>

using namespace desktop;

namespace
{
using Photos = std::vector<int>;

Photos shown(const SideBySide & beside)
{
    return {beside.shown().begin(), beside.shown().end()};
}

void finishZoom(LinkedViews & views)
{
    while (views.leader().isMoving())
        views.leader().animate(1000.0);
}

/// The part of the photo in the middle, and its long side on the screen.
void expectSamePlace(const LinkedViews & views)
{
    const auto length = [](const View & view) { return view.zoom() * std::max(view.photo().width, view.photo().height); };
    EXPECT_NEAR(length(views.view(0)), length(views.view(1)), 1.0);
    EXPECT_NEAR(views.view(0).centre().x, views.view(1).centre().x, 0.002f);
    EXPECT_NEAR(views.view(0).centre().y, views.view(1).centre().y, 0.002f);
}
}

TEST(SideBySide, OnlyTheActivePhotoIsExchanged)
{
    SideBySide beside;
    beside.start({4, 5, 6, 7}, 5);
    EXPECT_EQ(shown(beside), (Photos{5, 6}));
    EXPECT_EQ(beside.active(), 5);
    beside.choose(1);
    beside.exchange(1);
    EXPECT_EQ(shown(beside), (Photos{5, 7}));
    beside.exchange(1);
    EXPECT_EQ(shown(beside), (Photos{5, 7})) << "there is no other one after it";
    beside.exchange(-1);
    beside.exchange(-1);
    EXPECT_EQ(shown(beside), (Photos{5, 4})) << "the one that stays is left out";
    beside.choose(2);
    EXPECT_EQ(beside.active(), 4) << "there is no such place";
    EXPECT_EQ(beside.otherOf(0, 1), 6) << "of the place that is not active";
    EXPECT_FALSE(beside.otherOf(1, -1));

    beside.start({4, 5, 6}, 6);
    EXPECT_EQ(shown(beside), (Photos{5, 6}));
    EXPECT_EQ(beside.active(), 6);
    beside.start({1, 2}, 1);
    EXPECT_FALSE(beside.hasMore());
    EXPECT_FALSE(beside.other(1) || beside.other(-1));
}

TEST(SideBySide, TakingOutKeepsTheOtherAndTheLastPhoto)
{
    SideBySide beside;
    beside.start({1, 2, 3}, 1);
    EXPECT_TRUE(beside.takeOut());
    EXPECT_EQ(shown(beside), (Photos{3, 2}));
    EXPECT_EQ(beside.active(), 3);
    EXPECT_TRUE(beside.takeOut());
    EXPECT_EQ(shown(beside), (Photos{2}));
    EXPECT_FALSE(beside.takeOut());
    EXPECT_EQ(beside.active(), 2);

    beside.start({1, 2, 3}, 2);
    beside.drop([](int photo) { return photo == 3; });
    EXPECT_EQ(beside.active(), 2) << "another photo has left the disk";
    EXPECT_EQ(shown(beside), (Photos{2, 1}));
    beside.drop([](int) { return true; });
    EXPECT_FALSE(beside.isOpen());
    EXPECT_EQ(beside.active(), -1);
}

TEST(LinkedViews, ShowTheSamePartOfPhotosWithOtherPixels)
{
    LinkedViews views(2);
    views.view(0).setCanvas({800, 900});
    views.view(1).setCanvas({800, 900});
    views.setPhotoSize(0, {6000, 4000});
    views.setPhotoSize(1, {3000, 2000});
    views.leader().zoomBy(8.0, {600.0f, 500.0f});
    finishZoom(views);
    views.follow();
    expectSamePlace(views);
    EXPECT_GT(views.view(0).centre().x, 0.55f);
    views.lead(1);
    views.leader().pan(-200.0f, 100.0f);
    views.follow();
    expectSamePlace(views);
    views.setPhotoSize(0, {6000, 4001});
    views.setPhotoSize(1, {6000, 4000});
    views.leader().zoomTo(0.0, {});
    finishZoom(views);
    views.follow();
    EXPECT_TRUE(views.view(0).isFit());
    EXPECT_TRUE(views.view(1).isFit());
}

TEST(LinkedViews, APortraitBesideALandscapeKeepsThePlace)
{
    LinkedViews views(2);
    views.view(0).setCanvas({800, 900});
    views.view(1).setCanvas({800, 900});
    views.setPhotoSize(0, {6000, 4000});
    views.setPhotoSize(1, {4000, 6000});
    views.leader().zoomTo(1.0, {700.0f, 300.0f});
    finishZoom(views);
    views.follow();
    expectSamePlace(views);
    const model::Point place = views.leader().centre();
    for (int i = 0; i < 6; ++i)
        views.lead(size_t(1 - i % 2));
    EXPECT_NEAR(views.view(0).centre().x, place.x, 0.002f);
    EXPECT_NEAR(views.view(0).centre().y, place.y, 0.002f);
    for (const View * view : {&views.view(0), &views.view(1)})
    {
        EXPECT_GE(view->region().x, 0.0f);
        EXPECT_LE(view->region().x + view->region().width, 1.001f);
        EXPECT_LE(view->region().y + view->region().height, 1.001f);
    }
}

TEST(SideBySide, NoKeyReachesAFileOrAnotherPhoto)
{
    for (const Action action : {Action("recycle"), Action("rename"), Action("import"), Action("export"), Action("undo"), Action("redo"),
             Action("copy_settings"), Action("paste_settings"), Action("choose_settings"), Action("select_all"), Action("new_folder"),
             Action("open_folder"), Action("open_photo"), Action("settings"), Action("search"), Action("reset_all")})
        EXPECT_FALSE(worksSideBySide(action)) << action.info().name;

    const KeyTable keys;
    const auto found = [&](uint32_t key) {
        const auto action = keys.find({.key = key}, Scope::SideBySide, false);
        return action ? std::string(action->info().name) : std::string();
    };
    EXPECT_EQ(found('c'), "side_by_side");
    EXPECT_EQ(found('z'), "beside_zoom");
    EXPECT_EQ(found(KeyPress::Left), "beside_left");
    EXPECT_EQ(found(KeyPress::Down), "beside_next");
    EXPECT_EQ(found(KeyPress::Delete), "recycle") << "the window makes take_out of it";
    EXPECT_EQ(found(' '), "");
    EXPECT_EQ(keys.find({.key = 'c'}, Scope::Editor, false)->info().name, "toggle_crop");
}

TEST(SideBySide, LittleMemoryGivesSmallerPictures)
{
    EXPECT_GT(longestSideFor(uint64_t(4) << 30, 2), 6000);
    const int32_t side = longestSideFor(uint64_t(256) << 20, 2);
    EXPECT_LT(side, 4000);
    EXPECT_LE(2.0 * side * side * 4.0 * 4.0 / 3.0, double(uint64_t(128) << 20) * 1.01);
    EXPECT_EQ(longestSideFor(0, 2), 0);
}
