#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <core/file_system.h>
#include <gtest/gtest.h>

namespace fs = std::filesystem;

namespace
{
class FileReading : public testing::Test
{
protected:
    FileReading() { fs::create_directories(folder); }
    ~FileReading() override { fs::remove_all(folder); }

    std::unique_ptr<model::FileReader> open(const fs::path & name, const std::string & content)
    {
        std::ofstream(folder / name, std::ios::binary) << content;
        return core::DiskFileSystem().open(folder / name).value();
    }
    static std::string piece(const model::FileReader & file, uint64_t offset, size_t size)
    {
        std::string data(size, '?');
        data.resize(file.read(offset, std::as_writable_bytes(std::span(data))).value());
        return data;
    }

    const fs::path folder = fs::temp_directory_path() / std::format("pixellight_reader_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
};
}

TEST_F(FileReading, PiecesEndWithTheFile)
{
    const auto file = open(fs::path(u8"\u0150rs\u00E9g.CR2"), "0123456789");
    EXPECT_EQ(file->size(), 10u);
    EXPECT_EQ(file->name(), "\xC5\x90rs\xC3\xA9g.CR2");
    EXPECT_EQ(piece(*file, 7, 2), "78");
    EXPECT_EQ(piece(*file, 0, 10), "0123456789");
    EXPECT_EQ(piece(*file, 8, 100), "89");
    EXPECT_EQ(piece(*file, 3, 0), "");
    for (const uint64_t offset : {uint64_t(10), uint64_t(11), uint64_t(1) << 32, uint64_t(1) << 63, UINT64_MAX})
        EXPECT_EQ(piece(*file, offset, 100), "") << offset;
}

TEST_F(FileReading, EmptyMissingAndFolder)
{
    const auto empty = open("empty.CR2", "");
    EXPECT_EQ(empty->size(), 0u);
    EXPECT_EQ(piece(*empty, 0, 4), "");
    core::DiskFileSystem disk;
    EXPECT_EQ(disk.open(folder / "missing.CR2").error().code, model::ErrorCode::NotFound);
    EXPECT_EQ(disk.open(folder / "missing" / "a.CR2").error().code, model::ErrorCode::NotFound);
    EXPECT_EQ(disk.open(folder / "empty.CR2" / "a.CR2").error().code, model::ErrorCode::NotFound);
    EXPECT_EQ(disk.open(folder).error().code, model::ErrorCode::Unsupported);
}

TEST_F(FileReading, ThreadsShareOneReader)
{
    std::string content;
    for (int i = 0; i < 100'000; ++i)
        content += std::format("{:08}", i);
    const auto file = open("large.CR2", content);
    std::atomic<int> wrong = 0;
    {
        std::vector<std::jthread> threads;
        for (int thread = 0; thread < 8; ++thread)
            threads.emplace_back([&, thread] {
                for (int i = thread; i < 4000; i += 8)
                    wrong += piece(*file, uint64_t(i) * 200, 200) != content.substr(size_t(i) * 200, 200);
            });
    }
    EXPECT_EQ(wrong, 0);
}
