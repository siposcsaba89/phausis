#include <fstream>
#include <gtest/gtest.h>
#include <sqlite3.h>
#include <catalog/imported_files.h>
#include <core/file_system.h>

namespace fs = std::filesystem;
using core::ImportedFile;
using core::ImportOrigin;

namespace
{
const std::chrono::local_seconds NOON = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + std::chrono::hours(12);

class ImportedFilesTest : public testing::Test
{
protected:
    ImportedFilesTest() :
        folder(fs::temp_directory_path() / ("pixellight_imported_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))),
        file(folder / fs::path(u8"k\u00E9pek") / "imported.db")
    {
    }
    ~ImportedFilesTest() override
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }

    fs::path folder, file;
};
}

TEST_F(ImportedFilesTest, KeepsEntriesAndPrefersThoseOfAnImport)
{
    const ImportedFile marked{"IMG_1.CR2", 100, NOON, "", "", ImportOrigin::Marked}, imported{"IMG_1.CR2", 100, NOON, "Canon", "abc"},
        without_time{"IMG_2.CR2", 100, {}, "", "", ImportOrigin::Marked};
    {
        const auto store = catalog::openImportedFiles(file);
        EXPECT_EQ(store->add(std::vector{marked, without_time}), 2u);
        EXPECT_EQ(store->add({&marked, 1}), 0u);
        EXPECT_EQ(store->add({&imported, 1}), 1u);
        EXPECT_EQ(store->add({&marked, 1}), 0u);
        EXPECT_EQ(store->removeMarked(std::vector{marked}), 0u) << "it was really imported";
    }
    const auto store = catalog::openImportedFiles(file);
    EXPECT_EQ(store->find(100), (std::vector{imported, without_time}));
    EXPECT_TRUE(store->find(101)->empty());
    EXPECT_EQ(store->removeMarked(std::vector{without_time}), 1u);
}

TEST_F(ImportedFilesTest, ReadsOnlyCopiesWithItsOwnLayout)
{
    const ImportedFile imported{"IMG_1.CR2", 100, NOON, "Canon", "abc"};
    const fs::path copy = folder / "copy.db", hostile = folder / "hostile.db";
    ASSERT_TRUE(catalog::openImportedFiles(file)->add({&imported, 1}));
    ASSERT_TRUE(catalog::copyImportedFiles(file, copy));
    EXPECT_EQ(catalog::readImportedCopy(copy), std::vector{imported});

    const std::string columns = "size INTEGER, time INTEGER, camera TEXT, hash TEXT, origin INTEGER";
    for (const std::string & layout : {
             "CREATE TABLE files (" + columns + ", name TEXT GENERATED ALWAYS AS (printf('%900000000s', 'x')) VIRTUAL)",
             "CREATE TABLE files (" + columns + ", name TEXT, CHECK (length(printf('%900000000s', name)) > 0))",
             "CREATE TABLE files (" + columns + ", name TEXT); CREATE INDEX more ON files (printf('%900000000s', size))"})
    {
        fs::remove(hostile);
        sqlite3 * database = nullptr;
        sqlite3_open(core::toUtf8(hostile).c_str(), &database);
        sqlite3_limit(database, SQLITE_LIMIT_LENGTH, 1 << 20);
        EXPECT_EQ(sqlite3_exec(database, layout.c_str(), nullptr, nullptr, nullptr), SQLITE_OK) << sqlite3_errmsg(database);
        sqlite3_close(database);
        const auto read = catalog::readImportedCopy(hostile);
        ASSERT_FALSE(read) << layout;
        EXPECT_NE(read.error().message.find("another layout"), std::string::npos) << read.error().message;
    }
}

TEST_F(ImportedFilesTest, NeverReplacesAFileItCannotUse)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file) << std::string(5000, 'x');
    const auto found = catalog::openImportedFiles(file)->find(1);
    ASSERT_FALSE(found);
    EXPECT_EQ(found.error().code, model::ErrorCode::Corrupt);
    EXPECT_EQ(fs::file_size(file), 5000u);

    fs::remove(file);
    sqlite3 * database = nullptr;
    sqlite3_open(core::toUtf8(file).c_str(), &database);
    sqlite3_exec(database, "PRAGMA user_version = 2", nullptr, nullptr, nullptr);
    sqlite3_close(database);
    EXPECT_EQ(catalog::openImportedFiles(file)->find(1).error().code, model::ErrorCode::Unsupported);
}
