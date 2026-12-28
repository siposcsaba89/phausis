#include <set>
#include <gtest/gtest.h>
#include <logic/photo_bursts.h>
#include <logic/photo_groups.h>

using namespace desktop;

namespace
{
using namespace std::chrono_literals;
using Groups = std::vector<std::vector<int>>;

constexpr std::chrono::local_seconds NOON = std::chrono::local_days(std::chrono::year(2026) / 8 / 14) + 12h;

const std::filesystem::path HERE("here"), THERE("there");

std::vector<BurstPhoto> taken(const std::vector<int> & seconds, std::chrono::local_seconds start = NOON)
{
    std::vector<BurstPhoto> photos;
    for (const int second : seconds)
        photos.push_back({int(photos.size()), start + std::chrono::seconds(second), "A camera", HERE.native()});
    return photos;
}

ListedFile file(const char * name, int second, core::Mark mark = {}, std::optional<float> sharpness = std::nullopt)
{
    ListedFile result({name, 1, 0});
    result.capture_time = NOON + std::chrono::seconds(second);
    result.mark = mark;
    result.sharpness = sharpness;
    return result;
}

/// Ten photos, of which 1 to 3 and 5 to 8 are groups.
struct List
{
    std::vector<int> photos{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    Groups groups{{1, 2, 3}, {5, 6, 7, 8}};
    int best = 1; /// the place in the group
    std::set<int> selected;
    PhotoGroups list;

    void arrange()
    {
        list.arrange(photos, groups, [this](const std::vector<int> & group) { return group[size_t(best)]; },
            [this](int photo) { return selected.contains(photo); });
    }
};
}

TEST(Bursts, NeedThreePhotosWithoutALongerPause)
{
    EXPECT_EQ(burstsOf(taken({0, 1, 2, 4, 5, 7, 7, 7, 8}), 1s), (Groups{{0, 1, 2}, {5, 6, 7, 8}}));
    EXPECT_EQ(burstsOf(taken({8, 7, 7, 4, 2, 1, 0}), 1s), (Groups{{0, 1, 2}, {4, 5, 6}})) << "the newest first";
    EXPECT_EQ(burstsOf(taken({0, 2, 4, 9, 14}), 2s), (Groups{{0, 1, 2}}));
    EXPECT_EQ(burstsOf(taken({0, 2, 4, 9, 14}), 5s), (Groups{{0, 1, 2, 3, 4}}));
    EXPECT_TRUE(burstsOf(taken({0, 1}), 5s).empty());
    EXPECT_TRUE(burstsOf({}, 1s).empty());
}

TEST(Bursts, HaveOneCameraAndOneFolderAlsoWhenOthersAreBetween)
{
    std::vector<BurstPhoto> photos = taken({0, 0, 1, 1, 2, 2});
    for (const size_t i : {1, 3, 5})
        photos[i].camera = "Another camera";
    EXPECT_EQ(burstsOf(photos, 1s), (Groups{{0, 2, 4}, {1, 3, 5}}));
    photos[2].folder = THERE.native();
    EXPECT_EQ(burstsOf(photos, 1s), (Groups{{1, 3, 5}}));
}

TEST(Bursts, EndAtMidnight)
{
    const std::chrono::local_seconds before = NOON + 12h - 3s;
    EXPECT_EQ(burstsOf(taken({0, 1, 2, 3, 4, 5}, before), 1s), (Groups{{0, 1, 2}, {3, 4, 5}}));
    EXPECT_EQ(burstsOf(taken({1, 2, 3, 4, 5}, before), 1s), (Groups{{2, 3, 4}}));
}

TEST(Bursts, TheBestIsPickedThenRatedThenSharpThenTheFirst)
{
    using core::Flag;
    std::vector<ListedFile> files{file("d", 3), file("c", 2), file("b", 1), file("a", 1)};
    const auto best = [&] { return bestOf({0, 1, 2, 3}, [&](int i) -> const ListedFile & { return files[size_t(i)]; }); };
    EXPECT_EQ(best(), 3);
    files[1].sharpness = 5.0f;
    files[2].sharpness = 7.0f;
    EXPECT_EQ(best(), 2);
    files[1].mark.rating = 2;
    EXPECT_EQ(best(), 1);
    files[0].mark.flag = Flag::Picked;
    EXPECT_EQ(best(), 0);
    files[2].mark = {.rating = 1, .flag = Flag::Picked};
    EXPECT_EQ(best(), 2);
}

TEST(Bursts, TheSharpestNeedsTwoResults)
{
    std::vector<ListedFile> files{file("a", 0), file("b", 1), file("c", 2)};
    const auto sharpest = [&] { return sharpestOf({0, 1, 2}, [&](int i) -> const ListedFile & { return files[size_t(i)]; }); };
    files[1].sharpness = 5.0f;
    EXPECT_EQ(sharpest(), -1);
    files[2].sharpness = 7.0f;
    EXPECT_EQ(sharpest(), 2);
    files[0].sharpness = 7.0f;
    EXPECT_EQ(sharpest(), 0);
}

TEST(Groups, AClosedOneIsOneEntryAndStandsForAllItsPhotos)
{
    List test;
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 2, 4, 6, 9}));
    EXPECT_EQ(test.list.withHidden({0, 2, 9}), (std::vector{0, 1, 2, 3, 9}));
    EXPECT_EQ(test.list.groupOf(3)->top, 2);
    EXPECT_FALSE(test.list.groupOf(4));
    test.list.open(*test.list.groupOf(7));
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 2, 4, 5, 6, 7, 8, 9}));
    EXPECT_EQ(test.list.withHidden({2, 6}), (std::vector{1, 2, 3, 6})) << "in an open group only the chosen photo is meant";
    test.list.close(*test.list.groupOf(7), 8);
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 2, 4, 8, 9}));
}

TEST(Groups, KeepWhatTheyShowUntilTheyAreClosedAgain)
{
    List test;
    test.arrange();
    test.best = 0;
    test.groups = {{1, 2, 3}, {5, 6, 7}};
    test.photos = {0, 1, 2, 3, 4, 5, 6, 7, 9};
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 2, 4, 6, 9})) << "another best photo changes nothing";
    test.groups = {{1, 3, 4}, {5, 6, 7}};
    test.photos = {0, 1, 3, 4, 5, 6, 7, 9};
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 1, 6, 9})) << "the one on top has gone";
}

TEST(Groups, NeverHideAChosenPhotoBehindAnotherOne)
{
    List test;
    test.selected = {3};
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 1, 2, 3, 4, 6, 9}));
    test.selected = {};
    test.arrange();
    EXPECT_TRUE(test.list.groupOf(3)->is_open) << "nothing closes by itself";

    List others;
    others.selected = {2, 5, 6};
    others.arrange();
    EXPECT_FALSE(others.list.groupOf(2)->is_open) << "it is on top";
    EXPECT_TRUE(others.list.groupOf(5)->is_open);

    List all;
    all.selected = {5, 6, 7, 8};
    all.arrange();
    EXPECT_FALSE(all.list.groupOf(5)->is_open);
}

TEST(Groups, StayTakenApart)
{
    List test;
    test.arrange();
    test.list.takeApart(*test.list.groupOf(2));
    test.arrange();
    EXPECT_EQ(test.list.entries(), (std::vector{0, 1, 2, 3, 4, 6, 9}));
    EXPECT_FALSE(test.list.groupOf(2));
    EXPECT_EQ(test.list.withHidden({2}), (std::vector{2}));
}
