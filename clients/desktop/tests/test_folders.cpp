#include <algorithm>
#include <gtest/gtest.h>
#include <logic/folder_tree.h>
#include <logic/photo_listing.h>

using namespace desktop;
namespace fs = std::filesystem;

namespace
{
#ifdef _WIN32
const fs::path ROOT = "D:\\";
#else
const fs::path ROOT = "/";
#endif

class Folders : public testing::Test
{
protected:
    Folders() : tree([this](const fs::path & folder) { asked.push_back(folder); })
    {
        tree.setPlaces({{ROOT, "Data"}});
    }

    void answer(const fs::path & folder, std::vector<fs::path> names)
    {
        std::erase(asked, folder);
        tree.setFolders(folder, names);
    }

    /// Two spaces for each step inside, + for open, * for the folder in the gallery and > for the keyboard.
    std::string text() const
    {
        std::string text;
        for (size_t i = 0; i < tree.rows().size(); ++i)
        {
            const FolderRow & row = tree.rows()[i];
            text += std::string(size_t(row.depth) * 2, ' ') + (int(i) == tree.cursor() ? ">" : "") + row.label +
                (row.is_open ? "+" : "") + (row.is_shown ? "*" : "") + "\n";
        }
        return text;
    }

    std::vector<fs::path> asked;
    FolderTree tree;
};
}

TEST_F(Folders, TheWayOpensStepByStep)
{
    tree.show(ROOT / "photos" / "2026" / "trip");
    EXPECT_EQ(asked, std::vector{ROOT});
    answer(ROOT, {"photos", "music"});
    EXPECT_EQ(asked, std::vector{ROOT / "photos"});
    answer(ROOT / "photos", {"2026", "2025"});
    answer(ROOT / "photos" / "2026", {"trip", "Garden"});
    EXPECT_TRUE(asked.empty());
    EXPECT_EQ(text(), "folders.computer\nData+\n  music\n  photos+\n    2025\n    2026+\n      Garden\n      >trip*\n");
    EXPECT_EQ(tree.takeRowToSee(), 7);
    answer(ROOT / "photos", {"2026", "2025", "2024"});
    EXPECT_EQ(tree.rows()[size_t(tree.cursor())].label, "trip");
    EXPECT_FALSE(tree.takeRowToSee());

    answer(ROOT / "photos", {"2025"});
    EXPECT_EQ(text(), "folders.computer\nData+\n  music\n  >photos+\n    2025\n");
}

TEST_F(Folders, NewsThatChangeNoRowChangeNoNumber)
{
    tree.show(ROOT / "photos");
    answer(ROOT, {"photos", "music"});
    static_cast<void>(tree.takeRowToSee());
    const uint64_t number = tree.number();
    tree.reload(ROOT);
    answer(ROOT, {"music", "photos"});
    EXPECT_EQ(tree.number(), number);
    tree.reload(ROOT);
    answer(ROOT, {"photos", "music", "new"});
    EXPECT_NE(tree.number(), number);
}

TEST_F(Folders, AMissingFolderOrAClosedOneEndsTheWay)
{
    tree.show(ROOT / "hidden" / "trip");
    answer(ROOT, {"photos"});
    EXPECT_TRUE(asked.empty());
    tree.show(ROOT / "photos" / "2026");
    asked.clear();
    tree.toggle(1);
    answer(ROOT / "photos", {"2026"});
    answer(ROOT, {"photos"});
    EXPECT_EQ(text(), "folders.computer\nData\n");
}

TEST_F(Folders, KeysMoveOpenAndClose)
{
    tree.setFavourites({ROOT / "photos"});
    tree.setRecent({ROOT / "music", ROOT / "photos"});
    EXPECT_EQ(text(), "folders.favourites\nphotos\nfolders.recent\nmusic\nfolders.computer\nData\n");
    tree.move(GridMove::Down, 10);
    EXPECT_EQ(tree.cursor(), 1);
    tree.move(GridMove::Up, 10);
    EXPECT_EQ(tree.cursor(), 1);
    tree.move(GridMove::Down, 10);
    EXPECT_EQ(tree.cursor(), 3);
    tree.move(GridMove::PageDown, 10);
    EXPECT_EQ(tree.cursor(), 5);
    tree.move(GridMove::Right, 10);
    answer(ROOT, {"b", "a"});
    tree.move(GridMove::Right, 10);
    EXPECT_EQ(tree.rows()[size_t(tree.cursor())].label, "a");
    tree.move(GridMove::Last, 10);
    EXPECT_EQ(tree.rows()[size_t(tree.cursor())].label, "b");
    tree.move(GridMove::Left, 10);
    EXPECT_EQ(tree.rows()[size_t(tree.cursor())].label, "Data");
    tree.move(GridMove::Left, 10);
    EXPECT_EQ(text(), "folders.favourites\nphotos\nfolders.recent\nmusic\nfolders.computer\n>Data\n");
    tree.move(GridMove::PageUp, 2);
    EXPECT_EQ(tree.cursor(), 3);
}

TEST_F(Folders, AnOldAnswerDoesNotHideANewFolder)
{
    tree.toggle(1);
    answer(ROOT, {"photos"});
    tree.toggle(2);
    tree.goToFolder(ROOT / "photos" / "new");
    tree.setFolders(ROOT / "photos", std::vector<fs::path>{});
    tree.setFolders(ROOT / "photos", std::vector<fs::path>{"new"});
    EXPECT_EQ(text(), "folders.computer\nData+\n  photos+\n    >new\n");
}

TEST_F(Folders, TheWayLeadsThroughAFolderThatWasEmpty)
{
    tree.toggle(1);
    answer(ROOT, {});
    tree.show(ROOT / "new");
    EXPECT_EQ(asked, std::vector{ROOT});
    answer(ROOT, {"new"});
    EXPECT_EQ(text(), "folders.computer\nData+\n  >new*\n");
    answer(ROOT, {});
    tree.show(ROOT / "missing");
    answer(ROOT, {});
    EXPECT_TRUE(asked.empty());
}

TEST_F(Folders, WhatWasOpenStaysOpen)
{
    tree.toggle(1);
    answer(ROOT, {"photos", "music"});
    tree.toggle(3);
    answer(ROOT / "photos", {"2026"});
    tree.reload(ROOT);
    answer(ROOT, {"photos", "new"});
    EXPECT_EQ(text(), "folders.computer\nData+\n  new\n  photos+\n    2026\n");
    tree.setFolders(ROOT / "photos", std::unexpected(model::Error{model::ErrorCode::AccessDenied, ""}));
    EXPECT_TRUE(tree.rows()[3].is_unreadable);
    EXPECT_FALSE(tree.rows()[3].can_open);
}

#ifdef _WIN32
TEST_F(Folders, OtherSpellingsOfTheSameFolder)
{
    tree.toggle(1);
    answer(ROOT, {fs::path(u8"K\u00C9PEK")});
    tree.show(fs::path(u8"d:/k\u00E9pek/x/../"));
    EXPECT_TRUE(tree.rows()[2].is_shown);
    tree.toggleFavourite(u8"D:\\k\u00E9pek\\");
    EXPECT_TRUE(tree.rows().back().is_favourite);
    tree.toggleFavourite(tree.rows().back().path);
    EXPECT_TRUE(tree.favourites().empty());
}
#endif

TEST(ChangedPlaces, OnlyPhotosAndFoldersCount)
{
    const ListedPlace root{"photos", true};
    const fs::path a = root.folder / "a", b = root.folder / "b";
    EXPECT_TRUE(placesOf({.files = {a / "1.CR2.json", a / "1.CR2.json.tmp", a}}, root).empty());
    EXPECT_EQ(placesOf({.files = {a / "1.xmp", b / "3.dng.XMP", b / "3.dng.xmp.tmp"}}, root), (std::vector<ListedPlace>{{a, false}, {b, false}}));
    EXPECT_EQ(placesOf({.files = {a / "1.CR2", a / "2.cr2", b / "3.dng"}}, root),
        (std::vector<ListedPlace>{{a, false}, {b, false}}));
    EXPECT_EQ(placesOf({.files = {a / "x" / "1.CR2", b / "3.dng"}, .folders = {a, a / "x"}}, root),
        (std::vector<ListedPlace>{{a, true}, {b, false}}));
    EXPECT_TRUE(placesOf({.folders = {a}}, {root.folder, false}).empty());
    EXPECT_EQ(placesOf({.files = {a / "1.CR2"}, .lost_track = true}, root), std::vector{root});
}

TEST(ChangedList, KnowsRenamedAndMovedPhotos)
{
    const auto file = [](const char * path, uint64_t size, int64_t time) {
        return catalog::FileStamp{path, size, time};
    };
    const std::vector files{file("a/1.CR2", 10, 1), file("a/2.CR2", 20, 2), file("a/3.CR2", 30, 3), file("a/4.CR2", 40, 4),
        file("a/5.CR2", 50, 5), file("a/6.CR2", 50, 5), file("a/7.CR2", 0, 7)};
    std::vector<KnownPhoto> known;
    for (const catalog::FileStamp & known_file : files)
        known.push_back({int(known.size()) + 100, &known_file});
    const std::vector listed{file("a/1.CR2", 10, 1), file("a/2.CR2", 21, 9), file("b/3.CR2", 30, 3), file("a/four.CR2", 40, 4),
        file("a/copy of five.CR2", 50, 5), file("a/new.CR2", 0, 7)};
    EXPECT_EQ(compareLists(known, listed), (ListChanges{.added = {4, 5},
        .renamed = {{102, 2}, {103, 3}},
        .changed = {{101, 1}},
        .removed = {104, 105, 106}}));
}
