#include <format>
#include <fstream>
#include <set>
#include <thread>
#include <core/photo_changes.h>
#include <gtest/gtest.h>
#include <logic/editor.h>
#include <logic/folder_tree.h>
#include <logic/gallery.h>
#include <logic/photo_listing.h>
#include "text_support.h"
#include "workspace_support.h"

using namespace desktop;

namespace
{
class FollowTest : public WorkspaceTest
{
protected:
    FollowTest() : folder(fs::temp_directory_path() / std::format("pixellight_files_{}",
        std::chrono::steady_clock::now().time_since_epoch().count()))
    {
        fs::create_directories(folder);
        std::ofstream(folder / "old.CR2") << "pixels";
        old = {fs::canonical(folder / "old.CR2")};
        renamed = {old.path.parent_path() / "new.CR2"};
        addPhoto(old);
        addPhoto(renamed);
        editor.open(old.path);
        settle();
    }
    ~FollowTest() override
    {
        fs::remove_all(folder);
    }

    void moveTo(std::optional<model::PhotoId> photo)
    {
        workspace->submitMove(old, photo, [photo] { return core::MovedFiles{photo.value_or(model::PhotoId()).path}; }, [](const auto &) {});
        settle();
    }

    fs::path folder;
    model::PhotoId old, renamed;
    Editor editor{*workspace, workers, [] {}};
};
}

TEST_F(FollowTest, AMovedPhotoStaysOpen)
{
    ASSERT_NE(editor.document(), nullptr);
    const uint64_t number = editor.photoNumber();
    moveTo(renamed);
    ASSERT_NE(editor.document(), nullptr);
    EXPECT_EQ(editor.document()->photo(), renamed);
    EXPECT_EQ(editor.photoNumber(), number);
    EXPECT_FALSE(editor.isFollowing());
    EXPECT_EQ(workspace->find(old), nullptr);
}

TEST_F(FollowTest, ARemovedPhotoCloses)
{
    const uint64_t number = editor.photoNumber();
    moveTo({});
    EXPECT_EQ(editor.document(), nullptr);
    EXPECT_GT(editor.photoNumber(), number);
}

class GalleryTest : public WorkspaceTest
{
protected:
    GalleryTest() : folder(fs::temp_directory_path() / std::format("pixellight_gallery_{}",
        std::chrono::steady_clock::now().time_since_epoch().count()))
    {
        fs::create_directories(folder);
        folder = fs::canonical(folder);
        for (const char * name : {"a.CR2", "b.CR2", "c.CR2"})
            addPhoto({folder / name});
        gallery = std::make_unique<Gallery>(*workspace, ThumbnailServices{.source = source},
            Gallery::Callbacks{.on_change = [] {}, .on_problem = [](Message) {}, .on_ready = [] {}});
        gallery->sort({SortBy::Name, false});
        gallery->openFolder(folder);
        waitUntil([&] { return !gallery->isListing(); });
    }
    ~GalleryTest() override
    {
        gallery.reset();
        fs::remove_all(folder);
    }

    void waitUntil(const std::function<bool()> & reached)
    {
        for (int i = 0; i < 1000 && !reached(); ++i)
        {
            settle();
            gallery->update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        ASSERT_TRUE(reached());
    }
    void reject(int photo)
    {
        const std::vector<model::PhotoId> photos{{gallery->photos()[size_t(photo)].stamp.path}};
        ASSERT_TRUE(core::startMarking(*workspace, photos, {.flag = core::Flag::Rejected}).has_value());
        waitUntil([&] { return gallery->photos()[size_t(photo)].mark.flag == core::Flag::Rejected; });
    }

    fs::path folder;
    std::unique_ptr<Gallery> gallery;
};

TEST_F(GalleryTest, TheOrderStandsStillWhileItIsHeld)
{
    gallery->filter({.flags = {core::Flag::None}});
    const std::vector<int> before = gallery->shown();
    ASSERT_EQ(before.size(), 3u);
    gallery->select(before[1]);
    gallery->holdOrder();
    gallery->holdOrder();
    gallery->releaseOrder(); // one view has opened from another one
    reject(before[1]);
    waitUntil([&] { return !gallery->nextDeadline(); }); // nothing may wake the window for an order that is held
    EXPECT_EQ(gallery->shown(), before);
    EXPECT_EQ(gallery->current(), before[1]);
    gallery->releaseOrder();
    EXPECT_EQ(gallery->shown(), (std::vector{before[0], before[2]}));
    EXPECT_EQ(gallery->current(), before[2]);
}

TEST(FolderPanel, CollapsesAndShowsNewFolders)
{
#ifdef _WIN32
    const fs::path root = "D:\\";
#else
    const fs::path root = "/";
#endif
    std::vector<fs::path> asked;
    FolderTree tree([&](const fs::path & folder) { asked.push_back(folder); });
    tree.setPlaces({{root, "Data"}});
    tree.show(root / "a");
    tree.setFolders(root, std::vector<fs::path>{"a", "b"});
    tree.toggle(3);
    tree.setFolders(root / "b", std::vector<fs::path>{"inside"});
    EXPECT_EQ(tree.rows().size(), 5u);
    tree.collapse();
    ASSERT_EQ(tree.rows().size(), 4u);
    EXPECT_TRUE(tree.rows()[2].is_shown);

    asked.clear();
    tree.goToFolder(root / "b" / "new");
    EXPECT_EQ(asked, std::vector{root / "b"});
    tree.setFolders(root / "b", std::vector<fs::path>{"inside", "new"});
    EXPECT_EQ(tree.rows()[size_t(tree.cursor())].path, root / "b" / "new");
    EXPECT_TRUE(tree.rows()[2].is_shown);
}

TEST(JpegMarks, ComeFromNamesOnly)
{
    const fs::path folder = fs::temp_directory_path() / std::format("pixellight_jpegs_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(folder / "JPEG");
    fs::create_directories(folder / "Export");
    for (const char * name : {"a.CR2", "a.jpg", "b.CR2", "alone.JPG", "c.CR3", "d.nef", "raw.srw", "raw.jpg",
             "JPEG/b.jpg", "JPEG/other.jpg", "Export/a.jpg"})
        std::ofstream(folder / name) << "x";
    const auto disk = std::make_shared<core::DiskFileSystem>();
    core::EditFiles files(disk, folder / "data");
    PhotoListing listing{.root = folder};
    listPhotos(*disk, files, nullptr, {folder, true}, listing, [] { return true; }, [] {});
    std::set<std::string> photos;
    for (const core::CataloguedPhoto & photo : listing.photos)
        photos.insert(photo.photo.photo.path.lexically_relative(folder).generic_string());
    EXPECT_EQ(photos, (std::set<std::string>{"a.CR2", "b.CR2", "c.CR3", "d.nef", "alone.JPG", "JPEG/other.jpg"}));
    for (size_t i = 0; i < listing.photos.size(); ++i)
        EXPECT_EQ(listing.have_jpeg[i], listing.photos[i].photo.photo.path.filename() == "a.CR2");
    const auto hidden = [](const PhotoListing & listing) {
        size_t sum = 0;
        for (const auto & [_, count] : listing.hidden_jpegs)
            sum += count;
        return sum;
    };
    EXPECT_EQ(hidden(listing), 1u) << "raw.jpg, because PixelLight cannot read raw.srw";
    PhotoListing inside{.root = folder / "JPEG"};
    listPhotos(*disk, files, nullptr, {folder / "JPEG", false}, inside, [] { return true; }, [] {});
    EXPECT_EQ(inside.photos.size(), 1u);
    EXPECT_EQ(hidden(inside), 1u) << "b.jpg, whose raw photo is around the folder";
    fs::remove_all(folder);
}
