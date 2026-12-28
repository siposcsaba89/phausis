#include <cstdlib>
#include <format>
#include <fstream>
#include <core/folder_changes.h>
#include "workspace_support.h"

TEST_F(WorkspaceTest, FoldersAreMadeWithGoodNamesOnly)
{
    std::vector<model::Result<fs::path>> results;
    for (const char * name : {"trip", "trip", "a/b", "..", "NUL"})
        core::createFolder(*workspace, testPath("D:/photos"), name, [&](auto result) { results.push_back(std::move(result)); });
    settle();
    ASSERT_EQ(results.size(), 5u);
    EXPECT_EQ(results[0].value(), testPath("D:/photos/trip"));
    EXPECT_EQ(results[1].error().code, ErrorCode::AlreadyExists);
    for (size_t i = 2; i < 5; ++i)
        EXPECT_EQ(results[i].error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(files->folders, std::set<fs::path>{testPath("D:/photos/trip")});
}

TEST_F(WorkspaceTest, FoldersAreListedWithFullPathsAndByName)
{
    for (const std::string & file : {testPath("D:/photos/trip/a.CR2"), testPath("D:/photos/2020/08/b.CR2"), testPath("D:/photos/c.CR2")})
        files->files[file] = "";
    std::vector<fs::path> listed;
    core::listFolders(*workspace, testPath("D:/photos"), [&](auto result) { listed = std::move(result).value(); });
    settle();
    EXPECT_EQ(listed, (std::vector<fs::path>{testPath("D:/photos/2020"), testPath("D:/photos/trip")}));
}

TEST(FoldersOnTheDisk, OnlyEmptyOnesAreRemoved)
{
    const fs::path root = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_folders_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    core::DiskFileSystem disk;
    ASSERT_TRUE(disk.createFolder(root));
    const fs::path folder = root / "trip", content = folder / "desktop.ini";
    EXPECT_EQ(disk.createFolder(folder / "missing" / "x").error().code, ErrorCode::NotFound);
    ASSERT_TRUE(disk.createFolder(folder));
    EXPECT_EQ(disk.createFolder(folder).error().code, ErrorCode::AlreadyExists);

    std::ofstream(content) << "x";
#ifdef _WIN32
    ASSERT_EQ(std::system(std::format("attrib +h +s \"{}\"", content.string()).c_str()), 0);
    ASSERT_EQ(std::system(std::format("mklink /J \"{}\" \"{}\" >nul", (root / "link").string(), folder.string()).c_str()), 0);
    EXPECT_EQ(disk.removeEmptyFolder(root / "link").error().code, ErrorCode::Unsupported);
    EXPECT_TRUE(fs::exists(root / "link"));
    ASSERT_TRUE(disk.createFolder(root / "hidden"));
    ASSERT_EQ(std::system(std::format("attrib +h \"{}\"", (root / "hidden").string()).c_str()), 0);
    auto subfolders = disk.subfolders(root).value();
    std::ranges::sort(subfolders, {}, &core::Subfolder::name);
    ASSERT_EQ(subfolders.size(), 3u);
    EXPECT_TRUE(subfolders[0].name == "hidden" && subfolders[0].is_hidden && !subfolders[0].is_link);
    EXPECT_TRUE(subfolders[1].name == "link" && subfolders[1].is_link);
    EXPECT_TRUE(subfolders[2].name == "trip" && !subfolders[2].is_hidden && !subfolders[2].is_link);
    ASSERT_TRUE(disk.removeEmptyFolder(root / "hidden"));
#endif
    EXPECT_EQ(disk.removeEmptyFolder(folder).error().code, ErrorCode::NotEmpty);
    EXPECT_EQ(disk.removeEmptyFolder(root).error().code, ErrorCode::NotEmpty);
    EXPECT_TRUE(fs::exists(content));
    fs::remove(content);
    ASSERT_TRUE(disk.createFolder(folder / "inside"));
    EXPECT_EQ(disk.removeEmptyFolder(folder).error().code, ErrorCode::NotEmpty);
    ASSERT_TRUE(disk.removeEmptyFolder(folder / "inside"));
    EXPECT_TRUE(disk.removeEmptyFolder(folder));
    EXPECT_FALSE(fs::exists(folder));
    EXPECT_EQ(disk.removeEmptyFolder(folder).error().code, ErrorCode::NotFound);
    fs::remove_all(root);
}

#if defined(__linux__) && !defined(__ANDROID__)
TEST(RecycleBinOnTheDisk, KeepsFilesOfTheSameNameAndWhereTheyWere)
{
    const fs::path root = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_trash_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    const char * before = std::getenv("XDG_DATA_HOME");
    const std::optional<std::string> old = before ? std::optional<std::string>(before) : std::nullopt;
    ::setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    const auto read = [](const fs::path & file) {
        std::ifstream stream(file);
        return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    const fs::path photo = root / fs::path(u8"\u0150rs\u00E9g 100%") / "a.CR2", bin = root / "data" / "Trash";
    fs::create_directories(photo.parent_path());
    fs::create_directories(bin / "files");
    std::ofstream(bin / "files" / "a.2.CR2") << "without info";
    core::DiskFileSystem disk;
    for (const char * content : {"first", "second"})
    {
        std::ofstream(photo) << content;
        ASSERT_TRUE(disk.canRecycle(photo));
        const auto recycled = disk.recycle(photo);
        ASSERT_TRUE(recycled) << recycled.error().message;
        EXPECT_FALSE(fs::exists(photo));
    }
    EXPECT_EQ(read(bin / "files" / "a.CR2"), "first");
    EXPECT_EQ(read(bin / "files" / "a.2.CR2"), "without info");
    EXPECT_EQ(read(bin / "files" / "a.3.CR2"), "second");
    EXPECT_FALSE(fs::exists(bin / "info" / "a.2.CR2.trashinfo"));
    EXPECT_TRUE(read(bin / "info" / "a.3.CR2.trashinfo").starts_with(
        "[Trash Info]\nPath=" + root.string() + "/%C5%90rs%C3%A9g%20100%25/a.CR2\nDeletionDate="));
    EXPECT_FALSE(disk.canRecycle(photo.parent_path()));
    old ? ::setenv("XDG_DATA_HOME", old->c_str(), 1) : ::unsetenv("XDG_DATA_HOME");
    fs::remove_all(root);
}
#endif
