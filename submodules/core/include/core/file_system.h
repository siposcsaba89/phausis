#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <vector>
#include <model/error.h>

namespace core
{
/// Calls block, so they belong on a worker, and can come from several workers at once. A missing file gives NotFound,
/// a place where writing is not allowed AccessDenied.
class FileSystem
{
public:
    virtual ~FileSystem() = default;

    virtual bool exists(const std::filesystem::path & file) = 0;
    virtual model::Result<uint64_t> size(const std::filesystem::path & file) = 0;
    /// Returns at most limit bytes from the start.
    virtual model::Result<std::string> read(const std::filesystem::path & file,
        size_t limit = std::numeric_limits<size_t>::max()) = 0;
    /// The data is on the disk when it returns.
    virtual model::Result<void> write(const std::filesystem::path & file, std::string_view data) = 0;
    /// Replaces a file in one step: a crash leaves the old or the new one.
    virtual model::Result<void> replace(const std::filesystem::path & from, const std::filesystem::path & to) = 0;
    /// Fails when the new name exists.
    virtual model::Result<void> rename(const std::filesystem::path & from, const std::filesystem::path & to) = 0;
    virtual model::Result<void> remove(const std::filesystem::path & file) = 0;
    virtual model::Result<void> createFolders(const std::filesystem::path & folder) = 0;
    virtual model::Result<std::vector<std::filesystem::path>> fileNames(const std::filesystem::path & folder) = 0;
};

class DiskFileSystem : public FileSystem
{
public:
    bool exists(const std::filesystem::path & file) override;
    model::Result<uint64_t> size(const std::filesystem::path & file) override;
    model::Result<std::string> read(const std::filesystem::path & file, size_t limit) override;
    model::Result<void> write(const std::filesystem::path & file, std::string_view data) override;
    model::Result<void> replace(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> rename(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> remove(const std::filesystem::path & file) override;
    model::Result<void> createFolders(const std::filesystem::path & folder) override;
    model::Result<std::vector<std::filesystem::path>> fileNames(const std::filesystem::path & folder) override;
};

std::string toUtf8(const std::filesystem::path & path);
}
