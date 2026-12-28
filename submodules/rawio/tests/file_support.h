#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <vector>
#include <core/file_saver.h>
#include <core/file_system.h>
#include <gtest/gtest.h>

namespace fs = std::filesystem;

using Bytes = std::vector<uint8_t>;

class TemporaryFolder
{
public:
    TemporaryFolder()
    {
        std::random_device random;
        path = fs::temp_directory_path() / std::format("rawio_{:08x}{:08x}", random(), random());
        fs::create_directories(path);
    }
    ~TemporaryFolder()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }
    TemporaryFolder(const TemporaryFolder &) = delete;
    TemporaryFolder & operator=(const TemporaryFolder &) = delete;

    fs::path write(const fs::path & name, std::span<const uint8_t> data) const
    {
        std::ofstream file(path / name, std::ios::binary);
        file.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
        return path / name;
    }
    fs::path write(const fs::path & name, const std::string & text) const
    {
        return write(name, std::span(reinterpret_cast<const uint8_t *>(text.data()), text.size()));
    }

    fs::path path;
};

inline model::OpenFile fromDisk()
{
    return core::opener(std::make_shared<core::DiskFileSystem>());
}

inline model::SaveFile toDisk()
{
    return core::saver(std::make_shared<core::DiskFileSystem>());
}

inline Bytes readBytes(const fs::path & file)
{
    std::ifstream in(file, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

inline size_t fileCount(const fs::path & folder)
{
    return size_t(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

inline std::vector<uint16_t> toShorts(std::span<const std::byte> data)
{
    std::vector<uint16_t> values(data.size() / 2);
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = uint16_t(std::to_integer<int>(data[i * 2]) | std::to_integer<int>(data[i * 2 + 1]) << 8);
    return values;
}
