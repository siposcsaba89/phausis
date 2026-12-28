#include <chrono>
#include <format>
#include <fstream>
#include <span>
#include <sstream>
#include <core/file_saver.h>
#include <file_support.h>

namespace
{
using model::ExistingFile;

const fs::path PICTURE = testPath("D:/exports/a.jpg"), FOREIGN = testPath("D:/exports/a.jpg.old");

struct FileSaver : testing::Test
{
    std::shared_ptr<FakeFiles> disk = std::make_shared<FakeFiles>();
    model::SaveFile save = core::saver(disk);

    model::Result<void> write(const std::string & text, ExistingFile existing = ExistingFile::Replace)
    {
        return model::saveWhole(save, PICTURE, std::as_bytes(std::span(text)), existing);
    }
    void startAgain(const std::map<fs::path, std::string> & files)
    {
        disk->files = files;
        disk->changes = 0;
        disk->fail_at.reset();
    }
};

const std::map<fs::path, std::string> BEFORE{{PICTURE, "old"}, {FOREIGN, "foreign"}}, AFTER{{PICTURE, "new"}, {FOREIGN, "foreign"}};
}

TEST_F(FileSaver, ReplacingInStepsAlwaysLeavesAWholeFile)
{
    disk->replaces = false;
    startAgain(BEFORE);
    ASSERT_TRUE(write("new"));
    EXPECT_EQ(disk->files, AFTER);
    const int steps = disk->changes;
    ASSERT_GE(steps, 6);
    for (int step = 0; step < steps; ++step)
    {
        startAgain(BEFORE);
        disk->fail_at = step;
        disk->fail_from_there = false;
        const bool is_written = write("new").has_value();
        EXPECT_EQ(disk->files.at(PICTURE), is_written ? "new" : "old") << step;

        startAgain(BEFORE);
        disk->fail_at = step;
        disk->fail_from_there = true;
        static_cast<void>(write("new"));
        disk->fail_at.reset();
        EXPECT_EQ(disk->files.at(FOREIGN), "foreign") << step;
        EXPECT_TRUE(std::ranges::any_of(disk->files, [](const auto & file) {
            return file.first != FOREIGN && (file.second == "old" || (file.first == PICTURE && file.second == "new"));
        })) << step;
        static_cast<void>(save(PICTURE, ExistingFile::Keep));
        const std::string found = disk->files.contains(PICTURE) ? disk->files.at(PICTURE) : "nothing";
        EXPECT_TRUE(found == "old" || found == "new") << step << ": " << found;
        EXPECT_TRUE(std::ranges::none_of(disk->files, [](const auto & file) { return file.first.extension() == ".pixellight-old"; })) << step;
    }
}

TEST_F(FileSaver, NothingIsReplacedUnlessAsked)
{
    for (const bool replaces : {true, false})
    {
        disk->replaces = replaces;
        startAgain(BEFORE);
        EXPECT_EQ(write("new", ExistingFile::Keep).error().code, ErrorCode::AlreadyExists);
        disk->files.erase(PICTURE);
        {
            const auto file = save(PICTURE, ExistingFile::Keep).value();
            disk->files[PICTURE] = "of another program";
            EXPECT_EQ(file->finish().error().code, ErrorCode::AlreadyExists);
        }
        EXPECT_EQ(disk->files, (std::map<fs::path, std::string>{{PICTURE, "of another program"}, {FOREIGN, "foreign"}}));
    }
}

TEST_F(FileSaver, AWriteThatFailsHalfWayKeepsTheOldFile)
{
    const std::vector<std::byte> data(10);
    for (const bool replaces : {true, false})
    {
        disk->replaces = replaces;
        startAgain(BEFORE);
        {
            const auto file = save(PICTURE, ExistingFile::Replace).value();
            ASSERT_TRUE(file->append(data));
            disk->disk_full = true;
            EXPECT_FALSE(file->append(data));
            disk->disk_full = false;
        }
        EXPECT_EQ(disk->files, BEFORE);
    }
}

TEST(FileSaverOnTheDisk, TheStartIsWrittenAgainAndAnUnfinishedFileGoes)
{
    const fs::path folder = fs::temp_directory_path() / std::format("pixellight_saver_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(folder);
    const auto content = [&] {
        std::ostringstream text;
        text << std::ifstream(folder / "a.tif", std::ios::binary).rdbuf();
        return text.str();
    };
    const auto bytes = [](std::string_view text) { return std::as_bytes(std::span(text)); };
    const model::SaveFile save = core::saver(std::make_shared<core::DiskFileSystem>());
    for (const std::string end : {"first", "second"})
    {
        const auto file = save(folder / "a.tif", ExistingFile::Replace).value();
        ASSERT_TRUE(file->append(bytes("????")) && file->append(bytes(end)) && file->rewriteStart(bytes("head")));
        EXPECT_NE(content(), "head" + end);
        ASSERT_TRUE(file->finish());
        EXPECT_EQ(content(), "head" + end);
    }
    ASSERT_TRUE(save(folder / "a.tif", ExistingFile::Replace).value()->append(bytes("cut off")));
    EXPECT_EQ(content(), "headsecond");
    EXPECT_EQ(std::distance(fs::directory_iterator(folder), fs::directory_iterator()), 1);
    fs::remove_all(folder);
}
