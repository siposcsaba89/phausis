#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <common/data_lock.h>
#include <common/real_paths.h>
#include <common/settings.h>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace fs = std::filesystem;
using core::Value;
using model::ErrorCode;

namespace
{
class ClientFiles : public testing::Test
{
protected:
    ClientFiles() : folder(fs::canonical(fs::temp_directory_path()) /
        (std::string("pixellight clients ") + testing::UnitTest::GetInstance()->current_test_info()->name()))
    {
        fs::remove_all(folder);
        for (const char * name : {"Allowed Photos/Sub Folder", "Allowed Photos 2", "secret"})
            fs::create_directories(folder / name);
        for (const char * name : {"Allowed Photos/Long Name.CR2", "Allowed Photos 2/b.CR2", "secret/s.CR2"})
            std::ofstream(folder / name) << "photo";
    }
    ~ClientFiles() override
    {
        std::error_code error;
        fs::remove(allowed / "way out", error);
        fs::remove_all(folder, error);
    }

    model::Result<Value::Object> check(std::string_view command, Value::Object arguments,
        std::optional<std::vector<fs::path>> folders)
    {
        EXPECT_TRUE(core::checkCall(command, arguments));
        return common::withRealPaths(*core::findCommand(command), std::move(arguments), disk, folders);
    }

    void expectReal(const fs::path & path, const fs::path & real)
    {
        const auto checked = check("undo", {{"photo", core::toUtf8(path)}}, {{allowed}});
        ASSERT_TRUE(checked) << path;
        EXPECT_EQ(*core::find(*checked, "photo"), Value(core::toUtf8(real)));
    }

    void expectDenied(const fs::path & path)
    {
        const auto checked = check("undo", {{"photo", core::toUtf8(path)}}, {{allowed}});
        ASSERT_FALSE(checked) << path;
        EXPECT_EQ(checked.error().code, ErrorCode::AccessDenied);
        EXPECT_EQ(checked.error().message, "photo does not exist in an allowed folder");
    }

    core::DiskFileSystem disk;
    fs::path folder;
    fs::path allowed = folder / "Allowed Photos";
    fs::path photo = allowed / "Long Name.CR2";
};
}

TEST_F(ClientFiles, PathsMustLeadIntoAnAllowedFolder)
{
    expectReal(photo, photo);
    expectReal(allowed / "Sub Folder" / ".." / "Long Name.CR2", photo);
    expectDenied(allowed / ".." / "secret" / "s.CR2");
    expectDenied(folder / "Allowed Photos 2" / "b.CR2");
    expectDenied(folder / "secret" / "missing.CR2");
    expectDenied(allowed / "missing.CR2");
}

#ifdef _WIN32
TEST_F(ClientFiles, OtherSpellingsOfWindowsPaths)
{
    expectReal(folder / "ALLOWED photos" / "long name.cr2", photo);
    std::wstring short_name(1000, L'\0');
    short_name.resize(GetShortPathNameW(photo.c_str(), short_name.data(), DWORD(short_name.size())));
    expectReal(short_name, photo);

    ASSERT_EQ(std::system(("mklink /J \"" + (allowed / "way out").string() + "\" \"" + (folder / "secret").string() +
        "\" >nul").c_str()), 0);
    expectDenied(allowed / "way out" / "s.CR2");

    expectDenied(L"\\\\?\\" + photo.native());
    expectDenied(L"\\\\.\\" + photo.native());
    expectDenied(L"\\\\localhost\\" + photo.root_name().native().substr(0, 1) + L"$\\" + photo.relative_path().native());
    expectDenied(photo.native() + L":stream");
    expectDenied(photo.native() + L"::$DATA");
    expectDenied(allowed / "NUL");
}
#endif

TEST_F(ClientFiles, EveryPhotoAndFolderIsChecked)
{
    const std::string good = core::toUtf8(photo), bad = core::toUtf8(folder / "secret" / "s.CR2");
    const std::string good_folder = core::toUtf8(allowed), bad_folder = core::toUtf8(folder / "secret");
    EXPECT_TRUE(check("copy_settings", {{"from", good}, {"to", good}, {"settings", Value::List{"tint"}}}, {{allowed}}));
    EXPECT_FALSE(check("copy_settings", {{"from", good}, {"to", bad}, {"settings", Value::List{"tint"}}}, {{allowed}}));
    EXPECT_TRUE(check("export_start", {{"photos", Value::List{good}}, {"folder", good_folder}}, {{allowed}}));
    EXPECT_FALSE(check("export_start", {{"photos", Value::List{good, bad}}, {"folder", good_folder}}, {{allowed}}));
    EXPECT_FALSE(check("export_start", {{"photos", Value::List{good}}, {"folder", bad_folder}}, {{allowed}}));
    EXPECT_FALSE(check("list_photos", {{"folder", bad_folder}}, std::vector<fs::path>()));
    EXPECT_TRUE(check("list_photos", {{"folder", bad_folder}}, std::nullopt));
}

TEST_F(ClientFiles, OnlyOneHoldsTheLock)
{
    {
        const auto first = common::DataLock::take(folder / "data");
        ASSERT_TRUE(first);
        const auto second = common::DataLock::take(folder / "data");
        ASSERT_FALSE(second);
        EXPECT_EQ(second.error().message, common::ALREADY_RUNNING);
    }
    EXPECT_TRUE(common::DataLock::take(folder / "data"));
}

TEST_F(ClientFiles, SettingsKeepWhatTheyDoNotKnow)
{
    const fs::path file = folder / "data" / "settings.json";
    EXPECT_TRUE(common::readSettings(disk, file)->mcp_folders.empty());
    fs::create_directories(file.parent_path());
    std::ofstream(file) << R"({"theme": "dark", "mcp": {"other": 1}})";
    const std::vector<fs::path> folders{allowed, fs::path(L"D:/k\u00e9pek")};
    ASSERT_TRUE(common::writeSettings(disk, file, {folders}));
    EXPECT_EQ(common::readSettings(disk, file)->mcp_folders, folders);
    const std::string text = *disk.read(file, 10000);
    EXPECT_NE(text.find("dark"), std::string::npos);
    EXPECT_NE(text.find("other"), std::string::npos);

    std::ofstream(file) << R"({"mcp": {"allowed_folders": "D:/"}})";
    EXPECT_EQ(common::readSettings(disk, file).error().code, ErrorCode::Corrupt);
    std::ofstream(file) << "{";
    EXPECT_FALSE(common::writeSettings(disk, file, {}));
}
