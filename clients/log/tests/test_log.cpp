#include <csignal>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <gtest/gtest.h>
#include <log/log.h>
#include <log/log_files.h>

namespace fs = std::filesystem;

namespace
{
class LogFolder : public testing::Test
{
protected:
    LogFolder() : folder(fs::temp_directory_path() /
        (std::string("pixellight ") + testing::UnitTest::GetInstance()->current_test_info()->name()) / fs::path(u8"Fűző Ádám"))
    {
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    ~LogFolder() override
    {
        logging::finish();
        std::error_code ignored;
        fs::remove_all(folder.parent_path(), ignored);
    }

    void write(const std::string & name, const std::string & text = {})
    {
        std::ofstream(folder / name) << text;
    }
    static std::string read(const fs::path & file)
    {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), {}};
    }

    fs::path folder;
};
}

TEST_F(LogFolder, KeepsTheNewestLogsOfEachProgram)
{
    for (int i = 10; i < 25; ++i)
        write("2026-01-" + std::to_string(i) + "_10-00-00_window_7.log");
    write("2026-01-24_10-00-00_window_7.1.log");
    write("2026-01-01_10-00-00_cli_7.log");
    write("notes.log");
    logging::start({.folder = folder, .program = "window"});
    const auto logs = logging::filesIn(folder, logging::LOG_ENDING, "window");
    EXPECT_EQ(logs.size(), 11u);
    EXPECT_EQ(logs.back().filename(), "2026-01-16_10-00-00_window_7.log");
    EXPECT_TRUE(fs::exists(folder / "2026-01-24_10-00-00_window_7.1.log"));
    EXPECT_TRUE(fs::exists(folder / "2026-01-01_10-00-00_cli_7.log"));
    EXPECT_TRUE(fs::exists(folder / "notes.log"));
}

TEST_F(LogFolder, TellsEachUnexpectedEndOnce)
{
    logging::start({.folder = folder, .program = "window"});
    logging::warning("{} is damaged", 7);
    const fs::path own = logging::filesIn(folder, logging::LOG_ENDING).front();
    EXPECT_TRUE(read(own).contains("7 is damaged"));
    write("2026-01-02_10-00-00_window_7.log", "opened a photo\n");
    write("2026-01-03_10-00-00_cli_7.log", "stopped with Ctrl+C\n");
    write("2026-01-04_10-00-00_mcp_7.log", "crashed\n");
    write("2026-01-04_10-00-00_mcp_7" + std::string(logging::CRASH_ENDING));
    EXPECT_EQ(logging::takeUnexpectedEnds(folder).size(), 2u);
    EXPECT_TRUE(logging::takeUnexpectedEnds(folder).empty());
    logging::finish();
    EXPECT_TRUE(logging::takeUnexpectedEnds(folder).empty());
}

#ifndef _WIN32
TEST_F(LogFolder, ACrashLeavesItsPlace)
{
    const auto crash = [&](auto how) {
        logging::start({.folder = folder, .program = "cli"});
        how();
    };
    EXPECT_EXIT(crash([] { ::raise(SIGSEGV); }), testing::KilledBySignal(SIGSEGV), "");
    const auto crashes = logging::filesIn(folder, logging::CRASH_ENDING);
    ASSERT_EQ(crashes.size(), 1u);
    EXPECT_TRUE(read(crashes[0]).contains("log_tests+0x")) << read(crashes[0]);
    EXPECT_FALSE(read(crashes[0]).contains("/")) << "folders are private";
    EXPECT_TRUE(read(logging::filesIn(folder, logging::LOG_ENDING)[0]).contains("The program crashed: access violation"));
    EXPECT_EQ(logging::takeUnexpectedEnds(folder).size(), 1u);
    EXPECT_EXIT(crash([] { std::thread([] { throw std::runtime_error("no paper"); }).join(); }), testing::KilledBySignal(SIGABRT), "");
    EXPECT_TRUE(read(logging::filesIn(folder, logging::LOG_ENDING)[0]).contains("no paper"));
}
#endif

TEST_F(LogFolder, ALongLogKeepsItsFactsAndItsEnd)
{
    logging::start({.folder = folder, .program = "window"});
    logging::fact("a fact");
    for (int i = 0; i < 30000; ++i)
        logging::info("{} {}", i, std::string(80, 'x'));
    logging::finish();
    const auto logs = logging::filesIn(folder, logging::LOG_ENDING);
    ASSERT_EQ(logs.size(), 2u);
    EXPECT_LT(fs::file_size(logs[0]) + fs::file_size(logs[1]), 2'200'000u);
    EXPECT_TRUE(read(logs[0]).starts_with("a fact"));
    EXPECT_TRUE(read(logs[0]).contains("29999 "));
}
