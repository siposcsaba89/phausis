#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>
#include <common/settings_store.h>

namespace fs = std::filesystem;

namespace
{
class Store : public testing::Test
{
protected:
    void SetUp() override
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
    }
    void TearDown() override { fs::remove_all(m_folder); }

    void write(const std::string & text) const { std::ofstream(m_file, std::ios::binary) << text; }
    std::string text() const
    {
        std::ifstream stream(m_file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), {}};
    }

    const fs::path m_folder = fs::temp_directory_path() /
        std::format("pixellight store {}", testing::UnitTest::GetInstance()->current_test_info()->name());
    const fs::path m_file = m_folder / "settings.json";
};
}

TEST_F(Store, KeepsWhatOthersWriteAndTellsAboutIt)
{
    write(R"({"theme": "dark", "language": "hu"})");
    common::SettingsStore window(m_file), other(m_file);
    EXPECT_EQ(window.now().language, "hu");
    int told = 0;
    window.subscribe([&] { ++told; });
    other.change([](common::Settings & settings) { settings.mcp_folders = {"D:/photos"}; });
    window.change([](common::Settings & settings) { settings.exporting.quality = 90; });
    EXPECT_EQ(told, 1);
    EXPECT_EQ(window.now().mcp_folders.size(), 1u);
    EXPECT_EQ(common::SettingsStore(m_file).now(), window.now());
    EXPECT_NE(text().find("dark"), std::string::npos);
    window.change([](common::Settings & settings) { settings.exporting.quality = 90; });
    EXPECT_EQ(told, 1) << "nothing was changed";
}

TEST_F(Store, WritesLaterInTheRightOrder)
{
    common::SettingsStore store(m_file);
    std::function<void()> later;
    store.changeLater([](common::Settings & settings) { settings.language = "hu"; }, [&](auto write) { later = std::move(write); });
    EXPECT_EQ(store.now().language, "hu");
    EXPECT_EQ(common::SettingsStore(m_file).now().language, "");
    store.change([](common::Settings & settings) { settings.language = "en"; });
    later();
    EXPECT_EQ(common::SettingsStore(m_file).now().language, "en");
}

TEST_F(Store, LeavesADamagedFileAloneUntilItCanBeWritten)
{
    EXPECT_TRUE(common::SettingsStore(m_file).wasRead());
    write("{");
    common::SettingsStore store(m_file);
    EXPECT_FALSE(store.wasRead());
    EXPECT_EQ(store.now(), common::Settings());
    store.change([](common::Settings & settings) { settings.language = "hu"; });
    EXPECT_EQ(store.now().language, "hu");
    EXPECT_EQ(text(), "{");
    fs::remove(m_file);
    store.change([](common::Settings & settings) { settings.renaming.has_date = false; });
    EXPECT_EQ(common::SettingsStore(m_file).now().language, "hu");
}
