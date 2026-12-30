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
        (std::string("phausis clients ") + testing::UnitTest::GetInstance()->current_test_info()->name()))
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
    EXPECT_TRUE(check("list_new_photos", {{"source", "camera"}, {"folder", core::toUtf8(allowed)}}, {{allowed}}));
    EXPECT_FALSE(check("list_new_photos", {{"source", core::toUtf8(folder / "secret")}, {"folder", core::toUtf8(allowed)}}, {{allowed}}));
    EXPECT_FALSE(check("list_new_photos", {{"source", "camera"}, {"folder", core::toUtf8(folder / "secret")}}, {{allowed}}));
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
    EXPECT_TRUE(check("move_photos", {{"photos", Value::List{good}}, {"folder", good_folder}}, {{allowed}}));
    EXPECT_FALSE(check("move_photos", {{"photos", Value::List{good, bad}}, {"folder", good_folder}}, {{allowed}}));
    EXPECT_FALSE(check("move_photos", {{"photos", Value::List{good}}, {"folder", bad_folder}}, {{allowed}}));
    const auto known = check("find_photos", {}, {{allowed}});
    ASSERT_TRUE(known);
    EXPECT_EQ(*core::find(*known, "known_in"), Value(Value::List{core::toUtf8(allowed)})) << "only what is allowed";
    EXPECT_FALSE(check("find_photos", {{"known_in", Value::List{bad}}}, {{allowed}}));
    EXPECT_FALSE(check("move_paired_jpegs", {{"jpegs", Value::List{bad}}}, {{allowed}}));
    EXPECT_TRUE(check("create_folder", {{"folder", good_folder}, {"name", "x"}}, {{allowed}}));
    EXPECT_FALSE(check("create_folder", {{"folder", bad_folder}, {"name", "x"}}, {{allowed}}));
    EXPECT_FALSE(check("delete_empty_folder", {{"folder", bad_folder}}, {{allowed}}));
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
    const auto allow = [&](common::Settings & settings) -> model::Result<void> {
        settings.mcp_folders = folders;
        return {};
    };
    ASSERT_TRUE(common::changeSettings(disk, file, allow));
    EXPECT_EQ(common::readSettings(disk, file)->mcp_folders, folders);
    const std::string text = *disk.read(file, 10000);
    EXPECT_NE(text.find("dark"), std::string::npos);
    EXPECT_NE(text.find("other"), std::string::npos);

    std::ofstream(file) << R"({"mcp": {"allowed_folders": "D:/"}})";
    EXPECT_EQ(common::readSettings(disk, file).error().code, ErrorCode::Corrupt);
    std::ofstream(file) << "{";
    EXPECT_FALSE(common::changeSettings(disk, file, allow));
    EXPECT_EQ(*disk.read(file, 10), "{");
}

TEST_F(ClientFiles, ExportSettingsAreKeptAndBadOnesIgnored)
{
    const fs::path file = folder / "data" / "settings.json";
    fs::create_directories(file.parent_path());
    std::ofstream(file) << R"({"export": {"beside_photos": false, "longest_side": 5, "quality": 101, "format": "gif", "other": 1}})";
    EXPECT_EQ(common::readSettings(disk, file)->exporting, common::ExportSettings());
    const common::ExportSettings wanted{.beside_photos = false, .folder = allowed, .longest_side = 2048,
        .format = common::ExportFormat::Tiff, .colours = color::OutputSpace::AdobeRgb, .quality = 90};
    const common::ImportSettings importing{allowed, "{year}/{month}/{day}", core::PairChoice::Raw, true, true};
    ASSERT_TRUE(common::changeSettings(disk, file, [&](common::Settings & settings) -> model::Result<void> {
        settings.exporting = wanted;
        settings.importing = importing;
        settings.screen_colours = {{"a screen", "standard"}};
        settings.graphics_chip = {"0a1b", "A chip"};
        settings.renaming = {.has_date = false, .number = core::NumberPart::Counter};
        return {};
    }));
    EXPECT_EQ(common::readSettings(disk, file)->exporting, wanted);
    EXPECT_EQ(common::readSettings(disk, file)->importing, importing);
    EXPECT_EQ(common::readSettings(disk, file)->renaming, (common::RenameSettings{false, core::NumberPart::Counter}));
    EXPECT_EQ(common::readSettings(disk, file)->screen_colours.at("a screen"), "standard");
    EXPECT_EQ(common::readSettings(disk, file)->graphics_chip, (common::GraphicsChip{"0a1b", "A chip"}));
    EXPECT_NE(disk.read(file, 10000)->find("other"), std::string::npos);
}

TEST_F(ClientFiles, GallerySettingsAndAllowedFoldersDoNotTouchEachOther)
{
    const fs::path file = folder / "data" / "settings.json";
    fs::create_directories(file.parent_path());
    std::ofstream(file) << R"({"gallery": {"theme": "dark", "folders_width": "wide", "descending": false, "with_subfolders": true}})";
    common::GallerySettings gallery = common::readSettings(disk, file)->gallery;
    EXPECT_EQ(gallery.folders_width, common::GallerySettings().folders_width);
    EXPECT_FALSE(gallery.descending);
    EXPECT_FALSE(gallery.include_subfolders) << "the old key does not count";

    ASSERT_TRUE(common::changeSettings(disk, file, [&](common::Settings & settings) -> model::Result<void> {
        settings.mcp_folders = {allowed};
        return {};
    }));
    gallery.last_folder = fs::path(L"D:/k\u00e9pek");
    gallery.favourites = {allowed, folder / "secret"};
    gallery.sort_by = core::SortBy::Rating;
    gallery.info_shown = false;
    gallery.filmstrip_shown = false;
    gallery.filmstrip_height = 90.0f;
    gallery.filmstrip_height_upright = 180.0f;
    gallery.next_after_mark = true;
    gallery.touch_next_after_mark = false;
    gallery.group_bursts = true;
    gallery.burst_pause = 5;
    gallery.include_subfolders = true;
    gallery.folders_width = 300.0f;
    ASSERT_TRUE(common::changeSettings(disk, file, [&](common::Settings & settings) -> model::Result<void> {
        settings.gallery = gallery;
        settings.editor = {.curve_background = "off", .folded = std::vector<std::string>{"light", "from a newer version"},
            .section_order = {"curve", "light"}, .histogram_area = "visible_part", .map_shown = false};
        settings.language = "hu";
        settings.layout = "touch";
        settings.slider_hold = 500;
        settings.window = {.width = 1600, .height = 900, .has_position = true, .x = -1200, .y = 40, .is_maximised = true};
        return {};
    }));
    const auto read = common::readSettings(disk, file);
    EXPECT_EQ(read->gallery, gallery);
    EXPECT_EQ(read->editor.curve_background, "off");
    EXPECT_EQ(read->editor.folded, (std::vector<std::string>{"light", "from a newer version"}));
    EXPECT_EQ(read->editor.section_order, (std::vector<std::string>{"curve", "light"}));
    EXPECT_EQ(read->editor.histogram_area, "visible_part");
    EXPECT_FALSE(read->editor.map_shown);
    EXPECT_EQ(read->language, "hu");
    EXPECT_EQ(read->layout, "touch");
    EXPECT_EQ(read->slider_hold, 500);
    EXPECT_EQ(read->window, (common::WindowPlace{.width = 1600, .height = 900, .has_position = true, .x = -1200, .y = 40, .is_maximised = true}));
    EXPECT_EQ(read->mcp_folders, std::vector{allowed});
    EXPECT_NE(disk.read(file, 10000)->find("dark"), std::string::npos);
}
