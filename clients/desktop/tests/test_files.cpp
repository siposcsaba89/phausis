#include <format>
#include <fstream>
#include <set>
#include <gtest/gtest.h>
#include <logic/editor.h>
#include <logic/file_messages.h>
#include <logic/folder_tree.h>
#include <logic/key_commands.h>
#include <logic/photo_listing.h>
#include <logic/popup.h>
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
        workspace->submitMove(old, photo, [] { return core::MovedFiles(); }, [](const auto &) {});
        settle();
    }

    fs::path folder;
    model::PhotoId old, renamed;
    Editor editor{*workspace, workers, [] {}};
};

core::JobItem itemOf(const char * name, model::Result<core::MovedFiles> result)
{
    core::JobItem item{{fs::path("photos") / name}};
    item.result = result.transform([](const core::MovedFiles & moved) { return core::JobResult{.moved = moved}; });
    return item;
}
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
    for (const char * name : {"a.CR2", "a.jpg", "b.CR2", "alone.JPG", "c.CR3", "d.nef", "raw.rw2", "raw.jpg",
             "JPEG/b.jpg", "JPEG/other.jpg", "Export/a.jpg"})
        std::ofstream(folder / name) << "x";
    core::EditFiles files(std::make_shared<core::DiskFileSystem>(), folder / "data");
    PhotoListing listing{.root = folder};
    listPhotos(files, nullptr, {folder, true}, listing, [] { return true; }, [] {});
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
    EXPECT_EQ(hidden(listing), 1u) << "raw.jpg, because PixelLight cannot read raw.rw2";
    PhotoListing inside{.root = folder / "JPEG"};
    listPhotos(files, nullptr, {folder / "JPEG", false}, inside, [] { return true; }, [] {});
    EXPECT_EQ(inside.photos.size(), 1u);
    EXPECT_EQ(hidden(inside), 1u) << "b.jpg, whose raw photo is around the folder";
    fs::remove_all(folder);
}

TEST(FileMessages, SayWhatHappened)
{
    core::Job job{.kind = core::JobKind::Move};
    job.items.push_back(itemOf("a.CR2", core::MovedFiles{.photo = "b/a.CR2",
        .left = {{"photos/a.JPG", "", true}, {"photos/a.txt", "", false}}}));
    job.items.push_back(itemOf("b.CR2", std::unexpected(model::Error{model::ErrorCode::AlreadyExists, ""})));
    job.items.push_back(itemOf("c.CR2", std::unexpected(model::Error{model::ErrorCode::Cancelled, ""})));
    EXPECT_EQ(describeResult(job, "b")(ENGLISH), "a.CR2 was moved to b. b.CR2 could not be moved. A file with this name "
        "exists already. A file of the photo stayed behind: a.JPG");

    core::Job copied{.kind = core::JobKind::Move};
    copied.items.push_back(itemOf("a.CR2", core::MovedFiles{.photo = "b/a.CR2",
        .left = {{"photos/a.CR2", "", true}, {"photos/a.JPG", "", true}}, .is_copy = true}));
    EXPECT_EQ(describeResult(copied, "b")(ENGLISH), "a.CR2 was copied to b, but the originals could not be deleted. They are "
        "still in the old place: a.CR2, a.JPG");

    core::Job exported{.kind = core::JobKind::Export};
    exported.items.push_back({{"a.CR2"}, core::JobResult{.file = "b/a (2).jpg"}});
    EXPECT_EQ(describeResult(exported, "b")(ENGLISH), "a (2).jpg was saved in b.");
    exported.items.push_back({{"b.CR2"}, std::unexpected(model::Error{model::ErrorCode::GpuFailure, ""})});
    EXPECT_NE(describeResult(exported, "b")(ENGLISH).find("b.CR2 could not be exported."), std::string::npos);
    const DialogContent progress = describeProgress(ENGLISH, exported, [] {});
    EXPECT_EQ(progress.lines, std::vector<std::string>{"2 of 2"});
    EXPECT_EQ(progress.progress, 1.0f);

    core::Job renamed{.kind = core::JobKind::Rename};
    renamed.items.push_back({{"a.CR2"}, core::JobResult{.file = "x_1.CR2", .changed = true}});
    renamed.items.push_back({{"b.CR2"}, std::unexpected(model::Error{model::ErrorCode::AlreadyExists, ""})});
    EXPECT_EQ(describeRenaming(renamed, false)(ENGLISH), "The photo is now x_1.CR2. Ctrl+Z takes it back. b.CR2 could not be "
        "renamed. A file with this name exists already.");

    core::Job recycled{.kind = core::JobKind::Recycle};
    recycled.items.push_back(itemOf("a.CR2", core::MovedFiles()));
    EXPECT_FALSE(describeResult(recycled));

    const std::string not_empty = couldNotDeleteFolder("photos", {model::ErrorCode::NotEmpty, ""})(ENGLISH);
    EXPECT_NE(not_empty.find("desktop.ini"), std::string::npos);
    EXPECT_NE(whyNotRenamed("a.CR2", {model::ErrorCode::Busy, ""})(ENGLISH), ENGLISH("error.unknown"));

    core::PairedJpegs found;
    found.pairs = {{"a.jpg", "a.CR2", 3 << 20}, {"b.jpg", "b.CR2", 1, core::PairDoubt::Exported},
        {"c.jpg", "c.CR2", 1, core::PairDoubt::OtherCamera}, {"d.jpg", "d.CR2", 1, core::PairDoubt::OtherCamera}};
    EXPECT_EQ(sureJpegs(found), std::vector<fs::path>{"a.jpg"});
    const std::vector<DialogRow> rows = describePairs(ENGLISH, found);
    ASSERT_EQ(rows.size(), 4u);
    EXPECT_EQ(rows[0].value, "1 (3.0 MB)");
    EXPECT_EQ(rows[1].value, "3");
    EXPECT_EQ(rows[2], (DialogRow{ENGLISH("doubt.other_camera"), "2"}));
}

TEST(FileKeys, BelongToTheTextFieldWhileTyping)
{
    EXPECT_EQ(keyCommand({.key = KeyPress::Delete}, false), KeyCommand::Recycle);
    EXPECT_EQ(keyCommand({.key = KeyPress::Delete}, true), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = KeyPress::Delete, .shift = true}, false), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = KeyPress::F2}, false), KeyCommand::Rename);
    EXPECT_EQ(keyCommand({.key = 'e', .control = true}, false), KeyCommand::Export);
    EXPECT_EQ(keyCommand({.key = 'e'}, false), KeyCommand::ShowEditor);
    EXPECT_EQ(keyCommand({.key = KeyPress::F10, .shift = true}, false), KeyCommand::Menu);
}

TEST(ContextMenu, StaysInsideTheWindow)
{
    const model::Point menu = placeMenu({790.0f, 590.0f}, {200.0f, 300.0f}, {800, 600});
    EXPECT_GE(menu.x, 0.0f);
    EXPECT_LE(menu.x + 200.0f, 800.0f);
    EXPECT_LE(menu.y + 300.0f, 600.0f);
}

TEST(DropDownList, GoesWhereThereIsRoom)
{
    const ListPlace below = placeList({100.0f, 100.0f, 80.0f, 24.0f}, {200.0f, 300.0f}, {800, 600}, 4.0f);
    EXPECT_EQ(below.corner.y, 128.0f);
    EXPECT_EQ(below.height, 300.0f);
    const ListPlace above = placeList({700.0f, 560.0f, 24.0f, 24.0f}, {200.0f, 100.0f}, {800, 600}, 4.0f);
    EXPECT_EQ(above.corner.y, 456.0f);
    EXPECT_EQ(above.corner.x, 596.0f);
    const ListPlace scrolls = placeList({0.0f, 200.0f, 80.0f, 24.0f}, {200.0f, 900.0f}, {800, 600}, 4.0f);
    EXPECT_EQ(scrolls.corner.y + scrolls.height, 596.0f);
}
