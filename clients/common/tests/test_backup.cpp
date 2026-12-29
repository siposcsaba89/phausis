#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <gtest/gtest.h>
#include <catalog/imported_files.h>
#include <common/backup.h>
#include <core/file_saver.h>
#include <zip_file.h>

namespace fs = std::filesystem;

namespace
{
constexpr const char * MANIFEST = R"({"format_version": 1})";
constexpr const char * PRESET = R"({"format_version": 1, "settings": {"exposure": 1}})";
constexpr const char * OTHER_PRESET = R"({"format_version": 1, "settings": {"exposure": 2}})";
constexpr const char * EDIT_NAME = "IMG_1.CR2.0123456789abcdef.pixellight.json";
constexpr const char * EDIT_NAME_OF_CARD = "IMG_1.CR2.0123456789abcdef.00000000000000aa-5.pixellight.json";

using Contents = std::map<std::string, std::string>;

std::string edit(int rating)
{
    return std::format(R"({{"format_version": 1, "photo_name": "IMG_1.CR2", "photo_size": 5, "photo_hash": "00000000000000aa", "rating": {}, )"
        R"("position": 0, "history": []}})", rating);
}

std::string look(const std::string & name, double middle)
{
    return std::format(R"({{"name": "{}", "version": 1, "label": "Mine", "cameras": ["Canon EOS 77D"], "variant": "matrix", "quality": "good", )"
        R"("picture_style": "Standard", "matrix_cam_wb_to_srgb": [[1, 0, 0], [0, 1, 0], [0, 0, 1]], )"
        R"("tone_curve": {{"x": [0, 0.5, 1], "y": [0, {}, 1]}}}})", name, middle);
}

class FullDisk : public core::DiskFileSystem
{
public:
    model::Result<void> write(const fs::path & file, std::string_view data) override
    {
        if (file.filename().string().starts_with(refused))
            return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the drive is full"});
        return DiskFileSystem::write(file, data);
    }

    std::string refused = "nothing";
};

class BackupTest : public testing::Test
{
protected:
    void SetUp() override
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
    }
    void TearDown() override { fs::remove_all(m_folder); }

    common::BackupPlaces places(const char * computer) const { return {m_folder / computer, m_folder / computer / "settings.json"}; }
    void write(const fs::path & file, const std::string & text) const
    {
        fs::create_directories((m_folder / file).parent_path());
        std::ofstream(m_folder / file, std::ios::binary) << text;
    }
    std::string text(const fs::path & file) const
    {
        std::ifstream stream(m_folder / file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), {}};
    }
    Contents contents(const char * folder) const
    {
        Contents result;
        if (fs::exists(m_folder / folder))
            for (const auto & entry : fs::recursive_directory_iterator(m_folder / folder))
                if (entry.is_regular_file())
                    result[entry.path().lexically_relative(m_folder / folder).generic_string()] = text(entry.path());
        return result;
    }
    fs::path zip(const std::vector<std::pair<std::string, std::string>> & entries) const
    {
        const fs::path file = m_folder / std::format("{}.zip", ++m_zips);
        common::ZipFile zip(core::saver(m_files), file);
        for (const auto & [name, content] : entries)
            zip.add(name, content);
        EXPECT_TRUE(zip.finish());
        return file;
    }
    model::ErrorCode refusal(const fs::path & file) const
    {
        const auto read = common::readBackup(places("new"), file, *m_files);
        return read ? model::ErrorCode::Busy : read.error().code;
    }
    fs::path makeBackup() const
    {
        const auto written = common::writeBackup(places("old"), m_folder, m_files);
        EXPECT_TRUE(written) << written.error().message;
        return written ? written->file : fs::path();
    }
    common::RestoredBackup restore(const fs::path & file) const
    {
        const auto backup = common::readBackup(places("new"), file, *m_files);
        EXPECT_TRUE(backup) << backup.error().message;
        return backup ? common::restoreBackup(places("new"), *backup, *m_files) : common::RestoredBackup();
    }

    const fs::path m_folder = fs::temp_directory_path() / std::format("pixellight backup {}", testing::UnitTest::GetInstance()->current_test_info()->name());
    const std::shared_ptr<FullDisk> m_files = std::make_shared<FullDisk>();
    mutable int m_zips = 0;
};

const core::ImportedFile FIRST{.name = "IMG_1.CR2", .size = 5, .camera = "Canon"}, SECOND{.name = "IMG_2.CR2", .size = 6};
}

TEST_F(BackupTest, ComesBackOnAnotherComputer)
{
    const std::string name = "Canon #0123abcd";
    const std::string choices = R"({"format_version": 1, "in_use": [{"camera": "Canon EOS 77D", "picture_style": "Standard", "name": ")" + name +
        R"(", "version": 1}], "labels": []})";
    write(fs::path("old/edits") / EDIT_NAME, edit(3));
    write("old/edits/IMG_1.CR2.0123456789abcdef.pixellight.json.corrupt", "x");
    write("old/presets/Warm.json", PRESET);
    write("old/looks/Canon #0123abcd.json", look(name, 0.6));
    write("old/looks/choices.json", choices);
    write("old/settings.json", R"({"language": "hu"})");
    write("old/logs/x.log", "private");
    const auto open_store = catalog::openImportedFiles(m_folder / "old" / "imported.db");
    ASSERT_TRUE(open_store->add(std::vector{FIRST, SECOND}));

    const auto written = common::writeBackup(places("old"), m_folder, m_files);
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_EQ(written->left_out, 0u);
    EXPECT_EQ(written->content.settings->language, "hu");
    const common::RestoredBackup restored = restore(written->file);
    EXPECT_FALSE(restored.problem);
    EXPECT_EQ(restored.edits.added + restored.presets.added + restored.looks.added, 3u);
    EXPECT_EQ(restored.imported.added, 2u);
    const auto store = catalog::openImportedFiles(m_folder / "new" / "imported.db");
    EXPECT_EQ(store->find(5), std::vector{FIRST});
    EXPECT_EQ(text(fs::path("new/edits") / EDIT_NAME), edit(3));
    EXPECT_EQ(text("new/presets/Warm.json"), PRESET);
    EXPECT_EQ(text("new/looks/Canon #0123abcd.json"), look(name, 0.6));
    EXPECT_NE(text("new/looks/choices.json").find(name), std::string::npos);
    EXPECT_FALSE(fs::exists(m_folder / "new/settings.json"));

    const common::RestoredBackup again = restore(written->file);
    EXPECT_EQ(again.edits.same + again.presets.same + again.looks.same + again.imported.same, 5u);
    EXPECT_EQ(again.edits.added + again.presets.added + again.presets.renamed + again.looks.added + again.imported.added, 0u);
    EXPECT_NE(makeBackup(), written->file);
}

TEST_F(BackupTest, KeepsWhatIsThere)
{
    const std::string name = "Canon #0123abcd";
    write(fs::path("old/edits") / EDIT_NAME_OF_CARD, edit(3));
    write("old/edits/IMG_2.CR2.0123456789abcdef.pixellight.json", edit(3));
    write("old/presets/Warm.json", PRESET);
    write("old/looks/a.json", look(name, 0.6));
    ASSERT_TRUE(catalog::openImportedFiles(m_folder / "old" / "imported.db")->add(std::vector{FIRST, SECOND}));
    write(fs::path("new/edits") / EDIT_NAME, edit(1));
    write("new/edits/IMG_2.CR2.0123456789abcdef.pixellight.json", edit(1));
    write("new/presets/warm.json", OTHER_PRESET);
    write("new/looks/a.json", look(name, 0.7));
    core::ImportedFile own = FIRST;
    own.camera = "mine";
    ASSERT_TRUE(catalog::openImportedFiles(m_folder / "new" / "imported.db")->add(std::vector{own}));
    Contents before = contents("new");

    const fs::path file = makeBackup();
    const common::RestoredBackup restored = restore(file);
    EXPECT_FALSE(restored.problem);
    EXPECT_EQ(restored.edits.kept, 2u) << "the edit of the card would hide the one that is there";
    EXPECT_EQ(restored.presets.renamed, 1u);
    EXPECT_EQ(restored.looks.renamed, 1u);
    EXPECT_EQ(restored.imported.added, 1u);
    EXPECT_EQ(catalog::openImportedFiles(m_folder / "new" / "imported.db")->find(5), std::vector{own});
    EXPECT_EQ(text("new/presets/Warm (2).json"), PRESET);
    const Contents after = contents("new");
    for (const auto & [name, content] : before)
        if (!name.starts_with("imported.db"))
            EXPECT_EQ(after.at(name), content) << name;
    EXPECT_EQ(after.size(), before.size() + 2);

    const common::RestoredBackup again = restore(file);
    EXPECT_EQ(again.presets.same + again.looks.same, 2u);
    EXPECT_EQ(contents("new").size(), after.size());
}

TEST_F(BackupTest, LeavesOutWhatCannotBeRestored)
{
    write("old/presets/good.json", PRESET);
    write("old/presets/large.json", PRESET + std::string(1 << 20, ' '));
    write("old/presets/deep.json", std::string(100, '['));
    write("old/imported.db", std::string(5000, 'x'));
    const auto written = common::writeBackup(places("old"), m_folder, m_files);
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_EQ(written->content.presets.size(), 1u);
    EXPECT_EQ(written->left_out, 3u);
}

TEST_F(BackupTest, RefusesHostileAndDamagedFiles)
{
    for (const char * name : {"/etc/passwd", "../x.json", "presets/../x.json", "presets/a/b.json", "C:/x.json", "presets/C:x.json", "presets\\x.json",
             "presets/CON.json", "logs/x.log", "presets/x.exe", "presets/.json", "settings.lock", "presets/a\nb.json"})
        EXPECT_EQ(refusal(zip({{"manifest.json", MANIFEST}, {name, PRESET}})), model::ErrorCode::Corrupt) << name;
    EXPECT_EQ(refusal(zip({{"manifest.json", MANIFEST}, {"presets/x.json", PRESET}, {"presets/x.json", PRESET}})), model::ErrorCode::Corrupt);
    EXPECT_EQ(refusal(zip({{"presets/x.json", PRESET}})), model::ErrorCode::Corrupt);
    EXPECT_EQ(refusal(zip({{"manifest.json", R"({"format_version": 2})"}, {"new/x", ""}})), model::ErrorCode::Unsupported);
    EXPECT_EQ(refusal(zip({{"manifest.json", MANIFEST}, {"presets/x.json", std::string(2 << 20, ' ')}})), model::ErrorCode::Corrupt);
    EXPECT_EQ(refusal(zip({{"manifest.json", MANIFEST}, {"presets/x.json", std::string(1000, '[')}})), model::ErrorCode::Corrupt);
    EXPECT_EQ(refusal(zip({{"manifest.json", MANIFEST}, {"presets/x.json", PRESET}, {"imported.db", std::string(5000, 'x')}})), model::ErrorCode::Corrupt);
    std::vector<std::pair<std::string, std::string>> many{{"manifest.json", MANIFEST}};
    for (int i = 0; i < 60000; ++i)
        many.push_back({std::format("presets/{}.json", i), ""});
    EXPECT_EQ(refusal(zip(many)), model::ErrorCode::Corrupt);

    const fs::path good = zip({{"manifest.json", MANIFEST}, {"presets/x.json", PRESET + std::string(300, ' ')}});
    ASSERT_TRUE(common::readBackup(places("new"), good, *m_files));
    const std::string whole = text(good);
    for (size_t size = 0; size < whole.size(); size += 7)
    {
        write("cut.zip", whole.substr(0, size));
        EXPECT_EQ(refusal(m_folder / "cut.zip"), model::ErrorCode::Corrupt) << size;
    }
    const size_t list = whole.find("PK\x01\x02"), last = whole.rfind("PK\x01\x02");
    const auto changed = [&](size_t at, char value) {
        std::string damaged = whole;
        damaged[at] = value;
        write("changed.zip", damaged);
        return refusal(m_folder / "changed.zip");
    };
    EXPECT_EQ(changed(list + 41, '\xa1'), model::ErrorCode::Corrupt) << "a link";
    EXPECT_EQ(changed(last + 24, '\x01'), model::ErrorCode::Corrupt) << "it unpacks to more than it says";
    EXPECT_EQ(changed(whole.find("presets/x.json") + 16, 'x'), model::ErrorCode::Corrupt) << "damaged content";
    EXPECT_EQ(contents("new").size(), 0u);
}

TEST_F(BackupTest, AFailureInTheMiddleCanBeRepeated)
{
    for (const char * name : {"a", "b", "c"})
        write(std::format("old/presets/{}.json", name), PRESET);
    write("new/presets/a.json", OTHER_PRESET);
    const fs::path file = makeBackup();
    m_files->refused = "b.json";
    const common::RestoredBackup failed = restore(file);
    ASSERT_TRUE(failed.problem);
    EXPECT_EQ(failed.presets.renamed, 1u);
    EXPECT_EQ(text("new/presets/a.json"), OTHER_PRESET);
    m_files->refused = "nothing";
    const common::RestoredBackup repeated = restore(file);
    EXPECT_FALSE(repeated.problem);
    EXPECT_EQ(repeated.presets.same, 1u);
    EXPECT_EQ(repeated.presets.added, 2u);
    EXPECT_EQ(contents("new").size(), 4u);

    ASSERT_TRUE(catalog::openImportedFiles(m_folder / "old" / "imported.db")->add(std::vector{FIRST}));
    const fs::path with_list = makeBackup();
    m_files->refused = "imported.db";
    EXPECT_FALSE(common::readBackup(places("new"), with_list, *m_files));
    EXPECT_EQ(contents("new").size(), 4u);
}

TEST_F(BackupTest, SettingsKeepWhatBelongsToTheComputer)
{
    common::Settings now{.mcp_folders = {m_folder}, .layout = "touch", .graphics_chip = {"1", "chip"}};
    common::Settings backup{.mcp_folders = {"/"}, .language = "hu", .layout = "x", .graphics_chip = {"2", "other"}};
    backup.gallery.favourites = {m_folder, m_folder / "missing", "//computer/share", "relative"};
    backup.updates.is_allowed = true;
    backup.exporting.folder = m_folder / "missing";
    backup.exporting.beside_photos = false;
    const common::Settings restored = common::restoredSettings(now, common::withoutMissingFolders(backup, *m_files));
    EXPECT_EQ(restored.mcp_folders, now.mcp_folders);
    EXPECT_FALSE(restored.updates.is_allowed) << "only the user of this computer allows to look for updates";
    EXPECT_EQ(restored.graphics_chip, now.graphics_chip);
    EXPECT_EQ(restored.layout, "touch");
    EXPECT_EQ(restored.language, "hu");
    EXPECT_EQ(restored.gallery.favourites, std::vector{m_folder});
    EXPECT_FALSE(restored.exporting.folder);
    EXPECT_TRUE(restored.exporting.beside_photos);
}

TEST_F(BackupTest, LaterChangesOfTheUserOutliveTheRestore)
{
    const common::Settings before;
    common::Settings backup;
    backup.gallery.thumbnail_size = 100;
    backup.exporting.quality = 80;
    backup.renaming.has_date = false;
    common::Settings now = before;
    now.gallery.last_folder = m_folder;
    now.gallery.recent = {m_folder};
    now.exporting.quality = 60;
    now.language = "hu";
    const common::Settings ended = common::restoredAgain(now, before, backup);
    EXPECT_EQ(ended.gallery.thumbnail_size, 100);
    EXPECT_EQ(ended.gallery.last_folder, m_folder);
    EXPECT_EQ(ended.exporting.quality, 60);
    EXPECT_FALSE(ended.renaming.has_date);
    EXPECT_EQ(ended.language, "hu");
}
