#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <model/error.h>

namespace model
{
/// An open file. There is no position in it, so several threads can read from one object at once and need no lock. Windows still
/// reads for them one after the other; for reading side by side each thread opens the file.
class FileReader
{
public:
    virtual ~FileReader() = default;

    /// When it was opened. What is added later is not read.
    virtual uint64_t size() const = 0;
    /// Without folders, in UTF-8, for messages.
    virtual std::string name() const = 0;
    /// Any offset is allowed. Returns the number of bytes, which is smaller than asked only when the file ends there.
    virtual Result<size_t> read(uint64_t offset, std::span<std::byte> out) const = 0;
};

/// A missing file gives NotFound, a folder Unsupported, a file that this user may not read AccessDenied. Can come from several
/// threads at once.
using OpenFile = std::function<Result<std::unique_ptr<FileReader>>(const std::filesystem::path &)>;
}
