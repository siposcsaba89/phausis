#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <model/error.h>

namespace model
{
enum class ExistingFile
{
    Keep, /// writing fails with AlreadyExists
    Replace
};

/// A file that is being written. It has its name only after finish(). Without that nothing is left of it, and a file that was
/// there before stays as it is.
class FileWriter
{
public:
    virtual ~FileWriter() = default;

    virtual Result<void> append(std::span<const std::byte> data) = 0;
    /// Replaces what was written first, with as many bytes or fewer. Nothing can be appended afterwards.
    virtual Result<void> rewriteStart(std::span<const std::byte> data) = 0;
    /// The whole file is on the disk when it returns. AlreadyExists when a file to keep has appeared meanwhile.
    virtual Result<void> finish() = 0;
};

/// A missing folder gives NotFound, a place where writing is not allowed AccessDenied. Can come from several threads at once.
using SaveFile = std::function<Result<std::unique_ptr<FileWriter>>(const std::filesystem::path &, ExistingFile)>;

inline Result<void> saveWhole(const SaveFile & save, const std::filesystem::path & file, std::span<const std::byte> data,
    ExistingFile existing)
{
    return save(file, existing).and_then([&](const std::unique_ptr<FileWriter> & writer) {
        return writer->append(data).and_then([&] { return writer->finish(); });
    });
}
}
