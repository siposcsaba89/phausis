#include "recycle_bin.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <format>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include "core/file_system.h"

namespace fs = std::filesystem;

/// The trash of the freedesktop.org specification, which the file managers show and restore from.
namespace core
{
namespace
{
const std::string_view INFO_ENDING = ".trashinfo";

struct Trash
{
    fs::path folder;
    fs::path original; /// as the trash writes it down: from the top of the drive, or absolute in the home folder
};

std::unexpected<model::Error> refuse(const fs::path & file, const std::string & reason)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported,
        std::format("{} stays where it is, because {}", toUtf8(file), reason)});
}

std::string systemText(int error)
{
    return std::generic_category().message(error);
}

fs::path existingPart(fs::path folder)
{
    struct stat info;
    while (::stat(folder.c_str(), &info) != 0 && folder.has_relative_path())
        folder = folder.parent_path();
    return folder;
}

bool isOnDrive(const fs::path & path, dev_t drive)
{
    struct stat info;
    return ::stat(path.c_str(), &info) == 0 && info.st_dev == drive;
}

bool canWriteIn(const fs::path & folder)
{
    return ::access(folder.c_str(), W_OK | X_OK) == 0;
}

fs::path homeTrash()
{
    if (const char * data = std::getenv("XDG_DATA_HOME"); data && fs::path(data).is_absolute())
        return fs::path(data) / "Trash";
    if (const char * home = std::getenv("HOME"); home && fs::path(home).is_absolute())
        return fs::path(home) / ".local" / "share" / "Trash";
    return {};
}

fs::path driveTrash(const fs::path & top)
{
    const std::string user = std::to_string(::getuid());
    struct stat info;
    const fs::path shared = top / ".Trash";
    if (::lstat(shared.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && (info.st_mode & S_ISVTX) && canWriteIn(shared))
        return shared / user;
    return top / (".Trash-" + user);
}

bool isOwnFolderOrMissing(const fs::path & folder)
{
    struct stat info;
    if (::lstat(folder.c_str(), &info) != 0)
        return errno == ENOENT;
    return S_ISDIR(info.st_mode) && info.st_uid == ::getuid();
}

model::Result<Trash> findTrash(const fs::path & file)
{
    struct stat info;
    if (::lstat(file.c_str(), &info) != 0 || !S_ISREG(info.st_mode))
        return refuse(file, "it is not an ordinary file or does not exist");
    if (file.filename().native().size() + INFO_ENDING.size() > NAME_MAX)
        return refuse(file, "its name is too long for the recycle bin");
    std::error_code error;
    const fs::path folder = fs::canonical(file.parent_path(), error);
    if (error || !canWriteIn(folder))
        return refuse(file, "its folder is write-protected");

    const fs::path original = folder / file.filename();
    Trash trash{homeTrash(), original};
    if (trash.folder.empty() || !isOnDrive(existingPart(trash.folder), info.st_dev))
    {
        fs::path top = folder;
        while (top.has_relative_path() && isOnDrive(top.parent_path(), info.st_dev))
            top = top.parent_path();
        trash = {driveTrash(top), original.lexically_relative(top)};
        if (!isOwnFolderOrMissing(trash.folder))
            return refuse(file, "the recycle bin of its drive belongs to somebody else");
    }
    for (const char * part : {"files", "info"})
        if (const fs::path place = existingPart(trash.folder / part);
            !isOnDrive(place, info.st_dev) || !fs::is_directory(place, error) || !canWriteIn(place))
            return refuse(file, "there is no recycle bin on its drive, and none can be made");
    return trash;
}

int makeFolders(const fs::path & folder)
{
    if (::mkdir(folder.c_str(), S_IRWXU) == 0 || errno == EEXIST)
        return 0;
    if (errno != ENOENT || !folder.has_relative_path())
        return errno;
    if (const int error = makeFolders(folder.parent_path()))
        return error;
    return ::mkdir(folder.c_str(), S_IRWXU) == 0 || errno == EEXIST ? 0 : errno;
}

std::string percentEncoded(const fs::path & path)
{
    const std::string_view plain = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/";
    std::string text;
    for (const char c : path.native())
        text += plain.contains(c) ? std::string(1, c) : std::format("%{:02X}", static_cast<unsigned char>(c));
    return text;
}

std::string describe(const fs::path & original)
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    ::localtime_r(&now, &local);
    return std::format("[Trash Info]\nPath={}\nDeletionDate={:04}-{:02}-{:02}T{:02}:{:02}:{:02}\n", percentEncoded(original),
        local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
}

int writeNew(const fs::path & file, std::string_view text)
{
    const int handle = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (handle < 0)
        return errno;
    errno = 0;
    const bool written = ::write(handle, text.data(), text.size()) == ssize_t(text.size()) && ::fsync(handle) == 0;
    const int error = written ? 0 : errno ? errno : ENOSPC;
    ::close(handle);
    if (error)
        ::unlink(file.c_str());
    return error;
}

int moveWithoutReplacing(const fs::path & from, const fs::path & to)
{
    if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0)
        return 0;
    if (errno != EINVAL && errno != ENOSYS)
        return errno;
    struct stat info;
    if (::lstat(to.c_str(), &info) == 0)
        return EEXIST;
    if (errno != ENOENT)
        return errno;
    return ::rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
}
}

bool hasRecycleBin()
{
    return true;
}

model::Result<void> canRecycleFile(const fs::path & file)
{
    return findTrash(file).transform([](const Trash &) {});
}

model::Result<fs::path> recycleFile(const fs::path & file)
{
    const auto trash = findTrash(file);
    if (!trash)
        return std::unexpected(trash.error());
    const fs::path files = trash->folder / "files", infos = trash->folder / "info";
    for (const fs::path & folder : {files, infos})
        if (const int error = makeFolders(folder))
            return refuse(file, std::format("the recycle bin could not be made ({})", systemText(error)));

    const std::string text = describe(trash->original);
    int error = EEXIST;
    for (int number = 1; error == EEXIST; ++number)
    {
        const std::string name = number == 1 ? file.filename().native() :
            std::format("{}.{}{}", file.stem().native(), number, file.extension().native());
        const fs::path info = infos / (name + std::string(INFO_ENDING));
        error = writeNew(info, text);
        if (error)
            continue;
        error = moveWithoutReplacing(file, files / name);
        if (error)
            ::unlink(info.c_str());
    }
    if (error)
        return refuse(file, std::format("it could not be moved to the recycle bin ({})", systemText(error)));
    return fs::path();
}
}
