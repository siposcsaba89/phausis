#include <fstream>
#include <set>
#include <gtest/gtest.h>
#include <sqlite3.h>
#include <catalog/photo_cache.h>

namespace fs = std::filesystem;
using namespace catalog;

namespace
{
class PhotoCacheTest : public testing::Test
{
protected:
    PhotoCacheTest() :
        folder(fs::temp_directory_path() / ("pixellight_cache_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))),
        file(folder / fs::path(u8"gyors\u00EDt\u00F3 \u0151") / "thumbnails.db")
    {
    }
    ~PhotoCacheTest() override
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    std::unique_ptr<PhotoCache> open(size_t limit = 1 << 20)
    {
        return openPhotoCache(file, {.max_thumbnail_bytes = limit,
            .report = [this](const std::string &) { ++reports; }});
    }
    static std::vector<std::byte> picture(int value)
    {
        return std::vector<std::byte>(1000, std::byte(value));
    }

    fs::path folder, file;
    int reports = 0;
};

const FileStamp PHOTO{fs::path(u8"D:/k\u00E9pek/\u0151sz.CR2"), 100, 7};
}

TEST(CacheKeys, DifferWithEverythingThatChangesThePicture)
{
    std::set<std::string> keys{thumbnailKey(PHOTO), thumbnailKey(PHOTO, "", 1), thumbnailKey(PHOTO, "a", 1),
        thumbnailKey(PHOTO, "b", 1), thumbnailKey(PHOTO, "a", 2), thumbnailKey({PHOTO.path, 101, 7}),
        thumbnailKey({PHOTO.path, 100, 8}), thumbnailKey({"D:/other.CR2", 100, 7})};
    EXPECT_EQ(keys.size(), 8u);
    EXPECT_EQ(thumbnailKey(PHOTO, "a", 1), thumbnailKey(FileStamp(PHOTO), "a", 1));
}

TEST_F(PhotoCacheTest, KeepsPicturesAndFacts)
{
    const PhotoFacts facts{std::chrono::local_seconds(std::chrono::seconds(1'598'000'000))};
    {
        const auto cache = open();
        EXPECT_FALSE(cache->findThumbnail("a"));
        cache->storeThumbnail("a", picture(1));
        cache->storeThumbnail("a", picture(2));
        cache->storeFacts("a", facts);
        cache->storeFacts("b", {});
    }
    const auto cache = open();
    EXPECT_EQ(cache->findThumbnail("a"), picture(2));
    EXPECT_EQ(cache->findFacts("a"), facts);
    EXPECT_EQ(cache->findFacts("b"), PhotoFacts());
    EXPECT_FALSE(cache->findFacts("c"));
    EXPECT_EQ(reports, 0);
}

TEST_F(PhotoCacheTest, DropsWhatWasNotUsedForTheLongestTime)
{
    {
        const auto cache = open(10'000);
        for (int i = 0; i < 10; ++i)
            cache->storeThumbnail(std::to_string(i), picture(i));
        EXPECT_TRUE(cache->findThumbnail("0"));
    }
    const auto cache = open(10'000);
    EXPECT_TRUE(cache->findThumbnail("2"));
    cache->storeThumbnail("new", picture(50));
    EXPECT_FALSE(cache->findThumbnail("1"));
    EXPECT_FALSE(cache->findThumbnail("3"));
    for (const char * kept : {"0", "2", "4", "9", "new"})
        EXPECT_TRUE(cache->findThumbnail(kept)) << kept;
}

TEST_F(PhotoCacheTest, ReplacesADamagedFile)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << std::string(50'000, 'x');
    const auto cache = open();
    EXPECT_FALSE(cache->findThumbnail("a"));
    cache->storeThumbnail("a", picture(1));
    EXPECT_EQ(cache->findThumbnail("a"), picture(1));
    EXPECT_EQ(reports, 1);
}

TEST_F(PhotoCacheTest, GoesOnWithoutALockedFile)
{
    open()->storeThumbnail("a", picture(1));
    sqlite3 * other = nullptr;
    ASSERT_EQ(sqlite3_open(reinterpret_cast<const char *>(file.u8string().c_str()), &other), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(other, "PRAGMA locking_mode = EXCLUSIVE; BEGIN EXCLUSIVE", nullptr, nullptr, nullptr), SQLITE_OK);
    {
        const auto cache = open();
        for (int i = 0; i < 5; ++i)
        {
            EXPECT_FALSE(cache->findThumbnail("a"));
            cache->storeThumbnail("b", picture(2));
        }
        EXPECT_EQ(reports, 1);
    }
    sqlite3_close(other);
    EXPECT_EQ(open()->findThumbnail("a"), picture(1));
}
