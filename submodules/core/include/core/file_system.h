#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <model/error.h>
#include <model/file_reader.h>
#include "core/moved_files.h"
#include "core/verified_copy.h"

namespace core
{
/// Gets the number of bytes since the last call. False stops the work with Cancelled.
using CopyProgress = std::function<bool(uint64_t)>;

/// Gets the content of a file piece by piece. An error stops the reading and becomes its result.
using DataSink = std::function<model::Result<void>(std::string_view)>;

/// As counted by std::filesystem::file_time_type.
struct FileTimes
{
    std::optional<int64_t> created;
    std::optional<int64_t> modified;
};

struct ListedFile
{
    std::filesystem::path name;
    bool is_folder = false;
    uint64_t size = 0;
    FileTimes times = {};
    /// The same times on the clock of the camera that has written the file.
    std::optional<std::chrono::local_seconds> created = {};
    std::optional<std::chrono::local_seconds> modified = {};
};

struct Subfolder
{
    std::filesystem::path name;
    bool is_hidden = false;
    bool is_link = false;
};

/// A file that is being written. Without finish() a part of it can be left.
class NewFile
{
public:
    virtual ~NewFile() = default;

    virtual model::Result<void> append(std::string_view data) = 0;
    /// Replaces what was written first, with as many bytes or fewer. Only finish() can follow.
    virtual model::Result<void> rewriteStart(std::string_view data) = 0;
    /// Everything is on the disk when it returns.
    virtual model::Result<void> finish(const FileTimes & times) = 0;
};

/// Calls block, so they belong on a worker, and can come from several workers at once. A missing file gives NotFound,
/// a place where writing is not allowed AccessDenied.
class FileSystem
{
public:
    virtual ~FileSystem() = default;

    virtual bool exists(const std::filesystem::path & file) = 0;
    /// Also a link to one.
    virtual bool isFolder(const std::filesystem::path & path) = 0;
    virtual model::Result<uint64_t> size(const std::filesystem::path & file) = 0;
    /// A number that changes when the file is written again.
    virtual model::Result<int64_t> modified(const std::filesystem::path & file) = 0;
    /// Without links, and with upper and lower case as on the disk.
    virtual model::Result<std::filesystem::path> realPath(const std::filesystem::path & file) = 0;
    /// Returns at most limit bytes from the start.
    virtual model::Result<std::string> read(const std::filesystem::path & file,
        size_t limit = std::numeric_limits<size_t>::max()) = 0;
    /// For large files and pieces of them. A folder gives Unsupported.
    virtual model::Result<std::unique_ptr<model::FileReader>> open(const std::filesystem::path & file) = 0;
    /// The data is on the disk when it returns.
    virtual model::Result<void> write(const std::filesystem::path & file, std::string_view data) = 0;
    /// False when this file must go before another can take its name. Then replace() does nothing and gives Unsupported. Always
    /// true in the program's own folders.
    virtual bool replacesInOneStep(const std::filesystem::path & file) const = 0;
    /// By the path alone. False where every new file has the time of its writing. Then copy() is refused with AccessDenied, and
    /// so is NewFile::finish() with a time, so a caller that can do without must ask first and give none.
    virtual bool keepsDates(const std::filesystem::path & folder) const = 0;
    /// Replaces a file in one step: a crash leaves the old or the new one.
    virtual model::Result<void> replace(const std::filesystem::path & from, const std::filesystem::path & to) = 0;
    /// Fails when the new name exists.
    virtual model::Result<void> rename(const std::filesystem::path & from, const std::filesystem::path & to) = 0;
    virtual model::Result<void> remove(const std::filesystem::path & file) = 0;
    virtual model::Result<void> createFolders(const std::filesystem::path & folder) = 0;
    /// Fails when the name exists, or when the folder around it is missing.
    virtual model::Result<void> createFolder(const std::filesystem::path & folder) = 0;
    /// Never removes content: a folder with anything in it, also hidden files, gives NotEmpty. A link gives Unsupported.
    virtual model::Result<void> removeEmptyFolder(const std::filesystem::path & folder) = 0;
    /// With a start only the names that begin with it, in upper or lower case. That takes no longer in a large folder.
    virtual model::Result<std::vector<std::filesystem::path>> fileNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) = 0;
    /// The same for folders. Leaves out links.
    virtual model::Result<std::vector<std::filesystem::path>> folderNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) = 0;
    /// Also hidden ones and links to folders.
    virtual model::Result<std::vector<Subfolder>> subfolders(const std::filesystem::path & folder) = 0;
    /// Files and folders with their data, without links.
    virtual model::Result<std::vector<ListedFile>> listFiles(const std::filesystem::path & folder) = 0;
    /// Reads from start to end. From the drive means not from the memory of the system.
    virtual model::Result<void> stream(const std::filesystem::path & file, bool from_drive, const DataSink & sink) = 0;
    /// A new one beside the file, which gets its own name when it is whole.
    virtual std::filesystem::path temporaryName(const std::filesystem::path & file) const;
    /// AlreadyExists when the name exists.
    virtual model::Result<std::unique_ptr<NewFile>> createFile(const std::filesystem::path & file) = 0;
    /// Only then can rename() move the file there.
    virtual model::Result<bool> isSameDrive(const std::filesystem::path & file, const std::filesystem::path & folder) = 0;
    /// Fails when the recycle bin would perhaps not keep the file.
    virtual model::Result<void> canRecycle(const std::filesystem::path & file) = 0;
    /// Moves the file to the recycle bin and never deletes it: after a failure it is still there. Returns a second name of
    /// the file that could not be removed again, normally nothing.
    virtual model::Result<std::filesystem::path> recycle(const std::filesystem::path & file) = 0;

    /// For this user.
    virtual model::Result<uint64_t> freeSpace(const std::filesystem::path & folder) = 0;
    virtual model::Result<FileStamp> stamp(const std::filesystem::path & file) = 0;
    /// Makes a new file with the content and the times of another, which nobody can write meanwhile. The data is on the disk
    /// when it returns. AlreadyExists when the new name exists; after another failure a part of the copy can be left.
    /// Returns the stamp of the original.
    virtual model::Result<FileStamp> copy(const std::filesystem::path & file, const std::filesystem::path & new_file,
        const CopyProgress & progress) = 0;
    /// The number of equal bytes from the start. Reads the copy from the drive and not from the memory of the system.
    virtual model::Result<uint64_t> countEqual(const std::filesystem::path & file, const std::filesystem::path & copy,
        const CopyProgress & progress) = 0;
    /// Deletes originals for good, in this order. Before the first one goes, all of them and all copies must be there and
    /// unchanged, and no original may be in use or write-protected; otherwise all stay. When the first one cannot be deleted
    /// the others stay too. Returns those that are still there.
    virtual std::vector<LeftFile> removeCopied(const std::vector<VerifiedCopy> & copies) = 0;
};

/// False on a system without one. Then nothing can be recycled there.
bool hasRecycleBin();

class DiskFileSystem : public FileSystem
{
public:
    /// Gives a descriptor or an error like the function open() of the system. Not used on Windows.
    using OpenFile = std::function<int(const std::filesystem::path & file, int flags)>;
    explicit DiskFileSystem(OpenFile open = {}) : m_open(std::move(open)) {}

    bool exists(const std::filesystem::path & file) override;
    bool isFolder(const std::filesystem::path & path) override;
    model::Result<uint64_t> size(const std::filesystem::path & file) override;
    model::Result<int64_t> modified(const std::filesystem::path & file) override;
    model::Result<std::filesystem::path> realPath(const std::filesystem::path & file) override;
    model::Result<std::string> read(const std::filesystem::path & file, size_t limit) override;
    model::Result<std::unique_ptr<model::FileReader>> open(const std::filesystem::path & file) override;
    model::Result<void> write(const std::filesystem::path & file, std::string_view data) override;
    bool replacesInOneStep(const std::filesystem::path &) const override { return true; }
    bool keepsDates(const std::filesystem::path &) const override { return true; }
    model::Result<void> replace(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> rename(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> remove(const std::filesystem::path & file) override;
    model::Result<void> createFolders(const std::filesystem::path & folder) override;
    model::Result<void> createFolder(const std::filesystem::path & folder) override;
    model::Result<void> removeEmptyFolder(const std::filesystem::path & folder) override;
    model::Result<std::vector<std::filesystem::path>> fileNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) override;
    model::Result<std::vector<std::filesystem::path>> folderNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) override;
    model::Result<std::vector<Subfolder>> subfolders(const std::filesystem::path & folder) override;
    model::Result<std::vector<ListedFile>> listFiles(const std::filesystem::path & folder) override;
    model::Result<void> stream(const std::filesystem::path & file, bool from_drive, const DataSink & sink) override;
    model::Result<std::unique_ptr<NewFile>> createFile(const std::filesystem::path & file) override;
    model::Result<bool> isSameDrive(const std::filesystem::path & file, const std::filesystem::path & folder) override;
    model::Result<void> canRecycle(const std::filesystem::path & file) override;
    model::Result<std::filesystem::path> recycle(const std::filesystem::path & file) override;
    model::Result<uint64_t> freeSpace(const std::filesystem::path & folder) override;
    model::Result<FileStamp> stamp(const std::filesystem::path & file) override;
    model::Result<FileStamp> copy(const std::filesystem::path & file, const std::filesystem::path & new_file,
        const CopyProgress & progress) override;
    model::Result<uint64_t> countEqual(const std::filesystem::path & file, const std::filesystem::path & copy,
        const CopyProgress & progress) override;
    std::vector<LeftFile> removeCopied(const std::vector<VerifiedCopy> & copies) override;
private:
    OpenFile m_open;
};

/// The error that DiskFileSystem makes of one of the system.
std::unexpected<model::Error> diskFailure(const char * action, const std::filesystem::path & file, const std::error_code & error);

/// For modules that only read files and do not know the file system.
model::OpenFile opener(std::shared_ptr<FileSystem> files);

/// Writes a temporary file and then gives it the name, so a crash leaves the old or the new file. Where nothing can be
/// replaced in one step it takes several, and the old file can be left under another name, which EditFiles finds. Fails with
/// AccessDenied only when nothing can be written in the folder.
model::Result<void> writeInOneStep(FileSystem & files, const std::filesystem::path & file, std::string_view data);

/// The same for a file that must not exist yet. It is never replaced.
model::Result<void> writeNewFile(FileSystem & files, const std::filesystem::path & file, std::string_view data);

/// The folder for the data of all PixelLight programs of this user.
std::filesystem::path applicationDataFolder();

std::string toUtf8(const std::filesystem::path & path);
}
