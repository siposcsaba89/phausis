#pragma once

#include <cstdint>
#include <filesystem>
#include <utility>

namespace core
{
/// Tells whether a file is still the same one with the same content.
struct FileStamp
{
    uint64_t size = 0;
    int64_t time = 0; /// of the last change
    uint64_t drive = 0;
    uint64_t number = 0; /// of the file on its drive

    bool operator==(const FileStamp &) const = default;
};

/// The proof that a file has a copy on another drive: written completely, read back, the same, and under its final name.
/// Only DriveCopy can give it, and only with it a file can be removed for a move.
class VerifiedCopy
{
public:
    const std::filesystem::path & original() const { return m_original; }
    const FileStamp & originalStamp() const { return m_original_stamp; }
    const std::filesystem::path & copy() const { return m_copy; }
    const FileStamp & copyStamp() const { return m_copy_stamp; }
private:
    friend class DriveCopy;

    VerifiedCopy(std::filesystem::path original, FileStamp original_stamp, std::filesystem::path copy, FileStamp copy_stamp) :
        m_original(std::move(original)), m_original_stamp(original_stamp), m_copy(std::move(copy)), m_copy_stamp(copy_stamp)
    {
    }

    std::filesystem::path m_original;
    FileStamp m_original_stamp;
    std::filesystem::path m_copy;
    FileStamp m_copy_stamp;
};
}
