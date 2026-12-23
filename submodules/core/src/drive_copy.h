#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>
#include <model/error.h>
#include "core/file_system.h"
#include "core/moved_files.h"
#include "core/verified_copy.h"

namespace core
{
/// Copies the files of one photo to a folder on another drive and then deletes the originals. The steps are add() for each
/// file with the photo first, nameAll(), removeOriginals(). Until the last one nothing happens to the originals, and undo()
/// or the destructor takes the copies away again. Belongs to one thread at a time.
class DriveCopy
{
public:
    DriveCopy(std::shared_ptr<FileSystem> disk, std::filesystem::path folder);
    ~DriveCopy();
    DriveCopy(const DriveCopy &) = delete;
    DriveCopy & operator=(const DriveCopy &) = delete;

    /// Makes a copy with a temporary name, reads it back and compares it.
    model::Result<void> add(const std::filesystem::path & original, const std::filesystem::path & new_file,
        const CopyProgress & progress);
    /// Gives the copies their names, the photo last: where it is, everything is. Makes the subfolder when it is not empty.
    model::Result<void> nameAll(const std::filesystem::path & new_subfolder);
    /// Only after nameAll(). The photo goes first: when it stays, everything stays. Returns the originals that are left.
    std::vector<LeftFile> removeOriginals();
    /// Returns the files that could not be removed. Does nothing when removeOriginals() was called.
    std::vector<std::filesystem::path> undo();
    /// Removes temporary copies of the same files that an earlier crash has left. Returns those with other content.
    std::vector<std::filesystem::path> removeOldCopies();
private:
    struct Item
    {
        std::filesystem::path original;
        std::filesystem::path new_file;
        std::filesystem::path temporary;
        FileStamp stamp = {};
        std::optional<FileStamp> named = {}; /// when it has its name
    };

    model::Result<void> giveName(Item & item);
    bool isWhole(const Item & item, const std::filesystem::path & copy, const CopyProgress & progress);

    std::shared_ptr<FileSystem> m_disk;
    std::filesystem::path m_folder;
    std::vector<Item> m_items;
    std::filesystem::path m_made_folder;
    bool m_is_final = false;
};
}
