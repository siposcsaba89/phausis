#include "core/file_system.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <span>
#include <system_error>
#include <thread>
#include <utility>
#include <file_replacing.h>
#include <model/program_name.h>
#include "file_names.h"
#include "recycle_bin.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace core
{
std::unexpected<model::Error> diskFailure(const char * action, const fs::path & file, const std::error_code & error)
{
    model::ErrorCode code = model::ErrorCode::IoFailure;
    if (error == std::errc::no_such_file_or_directory)
        code = model::ErrorCode::NotFound;
    else if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error == std::errc::read_only_file_system)
        code = model::ErrorCode::AccessDenied;
    else if (error == std::errc::file_exists)
        code = model::ErrorCode::AlreadyExists;
    else if (error == std::errc::directory_not_empty)
        code = model::ErrorCode::NotEmpty;
    else if (error == std::errc::device_or_resource_busy)
        code = model::ErrorCode::Busy;
    return std::unexpected(model::Error{code,
        std::format("cannot {} {} (system error {})", action, toUtf8(file), error.value())});
}

namespace
{
const size_t BLOCK_SIZE = 1 << 16;
const size_t COPY_BLOCK = 1 << 20;
const size_t MOST_AT_ONCE = 1 << 30; /// more does not fit into one call of the systems
const uint64_t FLUSH_EVERY = 16 << 20; /// so that the progress is that of the drive
const std::align_val_t SECTOR{4096}; /// reading without the memory of the system needs it
const int TRIES = 20; /// while another part of the program or a virus scanner reads the file
const std::chrono::milliseconds BETWEEN_TRIES{100};

struct FreeBlock
{
    void operator()(char * data) const { ::operator delete(data, SECTOR); }
};
using Block = std::unique_ptr<char, FreeBlock>;

Block makeBlock()
{
    return Block(static_cast<char *>(::operator new(COPY_BLOCK, SECTOR)));
}

enum class Open
{
    Read,
    ReadLocked, /// nobody can write it meanwhile, as far as the system knows such a lock
    ReadFromDrive,
    Write,
    WriteNew
};

constexpr auto failure = &diskFailure;

std::unexpected<model::Error> writeFailure(const fs::path & file, const std::error_code & error)
{
    if (error == std::errc::no_space_on_device)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the disk is full"});
    return failure("write", file, error);
}

std::unexpected<model::Error> cancelled()
{
    return std::unexpected(model::Error{model::ErrorCode::Cancelled, "the job was cancelled"});
}

#ifdef _WIN32
const size_t WRITE_AT_ONCE = 1 << 24; /// some network drives take no more

std::error_code lastError()
{
    const DWORD error = GetLastError();
    if (error == ERROR_WRITE_PROTECT || error == ERROR_NETWORK_ACCESS_DENIED)
        return std::make_error_code(std::errc::permission_denied);
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION)
        return std::make_error_code(std::errc::device_or_resource_busy);
    if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL)
        return std::make_error_code(std::errc::no_space_on_device);
    return std::error_code(static_cast<int>(error), std::system_category());
}

int64_t toNumber(const FILETIME & time)
{
    return int64_t(uint64_t(time.dwHighDateTime) << 32 | time.dwLowDateTime);
}

FileStamp toStamp(const BY_HANDLE_FILE_INFORMATION & info)
{
    return {uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow, toNumber(info.ftLastWriteTime), info.dwVolumeSerialNumber,
        uint64_t(info.nFileIndexHigh) << 32 | info.nFileIndexLow};
}

class File
{
public:
    File(const fs::path & path, Open mode, const DiskFileSystem::OpenFile & = {})
    {
        const bool writes = mode == Open::Write || mode == Open::WriteNew;
        const DWORD share = writes ? 0 : FILE_SHARE_READ | FILE_SHARE_DELETE | (mode == Open::ReadLocked ? 0 : FILE_SHARE_WRITE);
        const DWORD creation = mode == Open::Write ? CREATE_ALWAYS : mode == Open::WriteNew ? CREATE_NEW : OPEN_EXISTING;
        m_handle = CreateFileW(path.c_str(), writes ? GENERIC_WRITE : GENERIC_READ, share, nullptr, creation,
            mode == Open::ReadFromDrive ? FILE_FLAG_NO_BUFFERING : FILE_ATTRIBUTE_NORMAL, nullptr);
        if (!isOpen() && mode == Open::ReadFromDrive && GetLastError() == ERROR_INVALID_PARAMETER)
            m_handle = CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    ~File()
    {
        if (isOpen())
            CloseHandle(m_handle);
    }
    File(const File &) = delete;
    File & operator=(const File &) = delete;

    bool isOpen() const
    {
        return m_handle != INVALID_HANDLE_VALUE;
    }
    bool read(char * data, size_t size, size_t & count)
    {
        DWORD result = 0;
        const bool ok = ReadFile(m_handle, data, static_cast<DWORD>(size), &result, nullptr);
        count = result;
        return ok;
    }
    bool readAt(uint64_t offset, std::byte * data, size_t size, size_t & count) const
    {
        OVERLAPPED place{};
        place.Offset = static_cast<DWORD>(offset);
        place.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD result = 0;
        const bool ok = ReadFile(m_handle, data, static_cast<DWORD>(size), &result, &place) || GetLastError() == ERROR_HANDLE_EOF;
        count = result;
        return ok;
    }
    std::optional<uint64_t> size() const
    {
        LARGE_INTEGER result;
        return GetFileSizeEx(m_handle, &result) ? std::optional(uint64_t(result.QuadPart)) : std::nullopt;
    }
    bool write(const char * data, size_t size)
    {
        while (size > 0)
        {
            const DWORD part = static_cast<DWORD>(std::min(size, WRITE_AT_ONCE));
            DWORD count = 0;
            if (!WriteFile(m_handle, data, part, &count, nullptr))
                return false;
            if (count != part)
            {
                SetLastError(ERROR_DISK_FULL);
                return false;
            }
            data += count;
            size -= count;
        }
        return true;
    }
    bool goToStart()
    {
        return SetFilePointerEx(m_handle, {}, nullptr, FILE_BEGIN);
    }
    bool flush()
    {
        return FlushFileBuffers(m_handle);
    }
    std::optional<FileStamp> stamp()
    {
        BY_HANDLE_FILE_INFORMATION info;
        return GetFileInformationByHandle(m_handle, &info) ? std::optional(toStamp(info)) : std::nullopt;
    }
    bool takeTimes(File & from)
    {
        FILETIME created, changed;
        return GetFileTime(from.m_handle, &created, nullptr, &changed) && SetFileTime(m_handle, &created, nullptr, &changed);
    }
    bool setTimes(const FileTimes & times)
    {
        if (!times.created && !times.modified)
            return true;
        const auto toFileTime = [](int64_t time) { return FILETIME{DWORD(uint64_t(time)), DWORD(uint64_t(time) >> 32)}; };
        const FILETIME created = toFileTime(times.created.value_or(0)), changed = toFileTime(times.modified.value_or(0));
        return SetFileTime(m_handle, times.created ? &created : nullptr, nullptr, times.modified ? &changed : nullptr);
    }
private:
    HANDLE m_handle = INVALID_HANDLE_VALUE;
};

/// FAT and exFAT keep the clock of the camera, and Windows converts it with the time difference of today, also for files
/// written in the other half of the year.
bool keepsLocalTime(const fs::path & folder)
{
    std::wstring root(32768, L'\0'), system(MAX_PATH + 1, L'\0');
    return GetVolumePathNameW(folder.c_str(), root.data(), DWORD(root.size())) &&
        GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, system.data(), DWORD(system.size())) &&
        std::wstring_view(system.c_str()).contains(L"FAT");
}

std::optional<std::chrono::local_seconds> toCameraClock(const FILETIME & time, bool is_local)
{
    const int64_t UNIX_START = 11'644'473'600;
    FILETIME local;
    SYSTEMTIME utc, shown;
    const bool ok = toNumber(time) != 0 && (is_local ? FileTimeToLocalFileTime(&time, &local) :
        FileTimeToSystemTime(&time, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &shown) &&
            SystemTimeToFileTime(&shown, &local));
    if (!ok)
        return std::nullopt;
    return std::chrono::local_seconds(std::chrono::seconds(toNumber(local) / 10'000'000 - UNIX_START));
}

struct NameInFolder
{
    fs::path name;
    bool is_folder = false; /// and no link
};

/// The system looks them up in its index of the folder and does not read all names.
model::Result<std::vector<NameInFolder>> namesWithStart(const fs::path & folder, const fs::path & start)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW(((folder / start) += L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch,
        nullptr, 0);
    if (search == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
        return {};
    if (search == INVALID_HANDLE_VALUE)
        return failure("read", folder, lastError());
    std::vector<NameInFolder> result;
    do
    {
        const bool is_link = found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && IsReparseTagNameSurrogate(found.dwReserved0);
        result.push_back({found.cFileName, !is_link && found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY});
    }
    while (FindNextFileW(search, &found));
    const DWORD error = GetLastError();
    FindClose(search);
    SetLastError(error);
    if (error != ERROR_NO_MORE_FILES)
        return failure("read", folder, lastError());
    return result;
}

model::Result<std::vector<Subfolder>> readSubfolders(const fs::path & folder)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
        FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
        return {};
    if (search == INVALID_HANDLE_VALUE)
        return failure("read", folder, lastError());
    std::vector<Subfolder> result;
    do
    {
        const std::wstring_view name = found.cFileName;
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name == L"." || name == L"..")
            continue;
        const bool is_link = found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && IsReparseTagNameSurrogate(found.dwReserved0);
        result.push_back({name, (found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0, is_link});
    }
    while (FindNextFileW(search, &found));
    const DWORD error = GetLastError();
    FindClose(search);
    SetLastError(error);
    if (error != ERROR_NO_MORE_FILES)
        return failure("read", folder, lastError());
    return result;
}

model::Result<std::vector<ListedFile>> readFolder(const fs::path & folder)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
        FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
        return {};
    if (search == INVALID_HANDLE_VALUE)
        return failure("read", folder, lastError());
    const bool is_local = keepsLocalTime(folder);
    const auto toTime = [](const FILETIME & time) { return toNumber(time) ? std::optional(toNumber(time)) : std::nullopt; };
    std::vector<ListedFile> result;
    do
    {
        const std::wstring_view name = found.cFileName;
        const bool is_link = found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && IsReparseTagNameSurrogate(found.dwReserved0);
        if (name == L"." || name == L".." || is_link)
            continue;
        result.push_back({name, (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
            uint64_t(found.nFileSizeHigh) << 32 | found.nFileSizeLow, {toTime(found.ftCreationTime), toTime(found.ftLastWriteTime)},
            toCameraClock(found.ftCreationTime, is_local), toCameraClock(found.ftLastWriteTime, is_local)});
    }
    while (FindNextFileW(search, &found));
    const DWORD error = GetLastError();
    FindClose(search);
    SetLastError(error);
    if (error != ERROR_NO_MORE_FILES)
        return failure("read", folder, lastError());
    return result;
}

/// A file that is about to go. While it is open nobody can change it. It never changes the protection of a file.
class LastLook
{
public:
    explicit LastLook(const fs::path & path)
    {
        for (int i = 0; i < TRIES; ++i)
        {
            m_handle = CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (m_handle != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION)
                break;
            std::this_thread::sleep_for(BETWEEN_TRIES);
            SetLastError(ERROR_SHARING_VIOLATION);
        }
    }
    ~LastLook()
    {
        close();
    }
    LastLook(LastLook && other) noexcept : m_handle(std::exchange(other.m_handle, INVALID_HANDLE_VALUE)) {}

    std::optional<FileStamp> stamp()
    {
        BY_HANDLE_FILE_INFORMATION info;
        if (m_handle == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(m_handle, &info))
            return std::nullopt;
        if (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
        {
            SetLastError(ERROR_ACCESS_DENIED);
            return std::nullopt;
        }
        return toStamp(info);
    }
    bool remove(const fs::path &)
    {
        FILE_DISPOSITION_INFO_EX at_once{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS};
        FILE_DISPOSITION_INFO on_close{TRUE};
        bool ok = SetFileInformationByHandle(m_handle, FileDispositionInfoEx, &at_once, sizeof(at_once));
        if (!ok && GetLastError() != ERROR_ACCESS_DENIED)
            ok = SetFileInformationByHandle(m_handle, FileDispositionInfo, &on_close, sizeof(on_close));
        const DWORD error = GetLastError();
        close();
        SetLastError(error);
        return ok;
    }
private:
    void close()
    {
        if (m_handle != INVALID_HANDLE_VALUE)
            CloseHandle(std::exchange(m_handle, INVALID_HANDLE_VALUE));
    }

    HANDLE m_handle = INVALID_HANDLE_VALUE;
};

bool move(const fs::path & from, const fs::path & to, bool replace)
{
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0));
}

/// Also a drive that is mounted as a folder.
bool isLinkedFolder(const fs::path & folder)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW(folder.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return false;
    FindClose(search);
    return found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && IsReparseTagNameSurrogate(found.dwReserved0);
}

bool makeFolder(const fs::path & folder)
{
    return CreateDirectoryW(folder.c_str(), nullptr);
}

bool removeFolder(const fs::path & folder)
{
    return RemoveDirectoryW(folder.c_str());
}

bool readDrive(const fs::path & path, uint64_t & drive)
{
    const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    BY_HANDLE_FILE_INFORMATION info;
    const bool ok = GetFileInformationByHandle(handle, &info);
    const DWORD error = GetLastError();
    CloseHandle(handle);
    SetLastError(error);
    drive = info.dwVolumeSerialNumber;
    return ok;
}
#else
std::error_code lastError()
{
    return std::error_code(errno, std::generic_category());
}

FileStamp toStamp(const struct stat & info)
{
#ifdef __APPLE__
    const timespec & time = info.st_mtimespec;
#else
    const timespec & time = info.st_mtim;
#endif
    return {uint64_t(info.st_size), int64_t(time.tv_sec) * 1'000'000'000 + time.tv_nsec, uint64_t(info.st_dev),
        uint64_t(info.st_ino)};
}

class File
{
public:
    File(const fs::path & path, Open mode, const DiskFileSystem::OpenFile & open = {})
    {
        const int flags = mode == Open::Write ? O_WRONLY | O_CREAT | O_TRUNC :
            mode == Open::WriteNew ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY;
        m_file = open ? open(path, flags) : ::open(path.c_str(), flags, 0666);
#ifdef POSIX_FADV_DONTNEED
        if (isOpen() && mode == Open::ReadFromDrive)
            ::posix_fadvise(m_file, 0, 0, POSIX_FADV_DONTNEED);
#endif
    }
    ~File()
    {
        if (isOpen())
            ::close(m_file);
    }
    File(const File &) = delete;
    File & operator=(const File &) = delete;

    bool isOpen() const
    {
        return m_file >= 0;
    }
    bool read(char * data, size_t size, size_t & count)
    {
        const ssize_t result = ::read(m_file, data, size);
        count = result > 0 ? static_cast<size_t>(result) : 0;
        return result >= 0;
    }
    bool readAt(uint64_t offset, std::byte * data, size_t size, size_t & count) const
    {
        ssize_t result;
        do
            result = ::pread(m_file, data, size, static_cast<off_t>(offset));
        while (result < 0 && errno == EINTR);
        count = result > 0 ? static_cast<size_t>(result) : 0;
        return result >= 0;
    }
    /// Nothing for a folder, which can be opened here.
    std::optional<uint64_t> size() const
    {
        struct stat info;
        return ::fstat(m_file, &info) == 0 && !S_ISDIR(info.st_mode) ? std::optional(uint64_t(info.st_size)) : std::nullopt;
    }
    bool write(const char * data, size_t size)
    {
        while (size > 0)
        {
            const ssize_t count = ::write(m_file, data, size);
            if (count < 0)
                return false;
            data += count;
            size -= static_cast<size_t>(count);
        }
        return true;
    }
    bool goToStart()
    {
        return ::lseek(m_file, 0, SEEK_SET) == 0;
    }
    bool flush()
    {
        return ::fsync(m_file) == 0;
    }
    std::optional<FileStamp> stamp()
    {
        struct stat info;
        return ::fstat(m_file, &info) == 0 ? std::optional(toStamp(info)) : std::nullopt;
    }
    bool takeTimes(File & from)
    {
        struct stat info;
        if (::fstat(from.m_file, &info) != 0)
            return false;
#ifdef __APPLE__
        const timespec times[2] = {info.st_atimespec, info.st_mtimespec};
#else
        const timespec times[2] = {info.st_atim, info.st_mtim};
#endif
        return ::futimens(m_file, times) == 0;
    }
    bool setTimes(const FileTimes & times)
    {
        if (!times.modified)
            return true;
        const auto time = fs::file_time_type(fs::file_time_type::duration(*times.modified));
        const auto since = std::chrono::file_clock::to_sys(time).time_since_epoch();
        const auto seconds = std::chrono::floor<std::chrono::seconds>(since);
        const timespec changed{time_t(seconds.count()), long(std::chrono::nanoseconds(since - seconds).count())};
        const timespec both[2] = {changed, changed};
        return ::futimens(m_file, both) == 0;
    }
private:
    int m_file = -1;
};

/// A file that is about to go.
class LastLook
{
public:
    explicit LastLook(const fs::path & path) : m_path(path) {}

    std::optional<FileStamp> stamp()
    {
        struct stat info;
        if (::lstat(m_path.c_str(), &info) != 0)
            return std::nullopt;
        if (!S_ISREG(info.st_mode) || !(info.st_mode & S_IWUSR))
        {
            errno = EACCES;
            return std::nullopt;
        }
        return toStamp(info);
    }
    bool remove(const fs::path & path)
    {
        return ::unlink(path.c_str()) == 0;
    }
private:
    fs::path m_path;
};

bool move(const fs::path & from, const fs::path & to, bool replace)
{
    std::error_code error;
    bool moved = false;
#ifdef RENAME_NOREPLACE
    moved = !replace && ::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0;
    if (!moved && !replace && errno != EINVAL && errno != ENOSYS)
        return false;
#endif
    if (!moved && !replace && ::link(from.c_str(), to.c_str()) == 0)
    {
        moved = ::unlink(from.c_str()) == 0 || errno == ENOENT;
        if (const int reason = errno; !moved)
        {
            ::unlink(to.c_str());
            errno = reason;
            return false;
        }
    }
    else if (!moved && !replace && errno == EEXIST)
        return false;
    if (!moved && !replace && fs::exists(to, error))
    {
        errno = EEXIST;
        return false;
    }
    if (!moved && ::rename(from.c_str(), to.c_str()) != 0)
        return false;
    File folder(to.parent_path(), Open::Read);
    if (folder.isOpen())
        folder.flush();
    return true;
}

struct NameInFolder
{
    fs::path name;
    bool is_folder = false; /// and no link
};

model::Result<std::vector<NameInFolder>> namesWithStart(const fs::path & folder, const fs::path & start)
{
    std::error_code error, ignored;
    std::vector<NameInFolder> result;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (fs::path name = it->path().filename(); nameKey(name).starts_with(nameKey(start)))
            result.push_back({std::move(name), it->symlink_status(ignored).type() == fs::file_type::directory});
    if (error)
        return failure("read", folder, error);
    return result;
}

model::Result<std::vector<Subfolder>> readSubfolders(const fs::path & folder)
{
    std::error_code error, ignored;
    std::vector<Subfolder> result;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (fs::path name = it->path().filename(); it->is_directory(ignored))
        {
            const bool is_hidden = name.native().starts_with('.');
            result.push_back({std::move(name), is_hidden, it->is_symlink(ignored)});
        }
    if (error)
        return failure("read", folder, error);
    return result;
}

std::optional<std::chrono::local_seconds> toLocalTime(time_t time)
{
    tm shown;
    if (!::localtime_r(&time, &shown))
        return std::nullopt;
    return std::chrono::local_seconds(std::chrono::seconds(::timegm(&shown)));
}

model::Result<std::vector<ListedFile>> readFolder(const fs::path & folder)
{
    std::error_code error;
    std::vector<ListedFile> result;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::error_code ignored;
        struct statx info;
        if (it->is_symlink(ignored) || ::statx(AT_FDCWD, it->path().c_str(), 0, STATX_BASIC_STATS | STATX_BTIME, &info) != 0)
            continue;
        ListedFile file{it->path().filename(), S_ISDIR(info.stx_mode), info.stx_size};
        const fs::file_time_type changed = it->last_write_time(ignored);
        if (!ignored)
            file.times.modified = changed.time_since_epoch().count();
        if (info.stx_mask & STATX_BTIME)
            file.created = toLocalTime(info.stx_btime.tv_sec);
        file.modified = toLocalTime(info.stx_mtime.tv_sec);
        result.push_back(std::move(file));
    }
    if (error)
        return failure("read", folder, error);
    return result;
}

bool isLinkedFolder(const fs::path & folder)
{
    std::error_code error;
    return fs::is_symlink(folder, error);
}

bool makeFolder(const fs::path & folder)
{
    return ::mkdir(folder.c_str(), 0777) == 0;
}

bool removeFolder(const fs::path & folder)
{
    return ::rmdir(folder.c_str()) == 0;
}

bool readDrive(const fs::path & path, uint64_t & drive)
{
    struct stat info;
    const bool ok = ::stat(path.c_str(), &info) == 0;
    drive = ok ? uint64_t(info.st_dev) : 0;
    return ok;
}
#endif

std::error_code missingWithoutFolder(const std::error_code & error)
{
    return error == std::errc::not_a_directory ? std::make_error_code(std::errc::no_such_file_or_directory) : error;
}

class DiskFile : public NewFile
{
public:
    DiskFile(const fs::path & path, const DiskFileSystem::OpenFile & open) : m_path(path), m_file(path, Open::WriteNew, open) {}

    bool isOpen() const
    {
        return m_file.isOpen();
    }
    model::Result<void> append(std::string_view data) override
    {
        m_waiting += data.size();
        if (!m_file.write(data.data(), data.size()) || (m_waiting >= FLUSH_EVERY && !m_file.flush()))
            return writeFailure(m_path, lastError());
        if (m_waiting >= FLUSH_EVERY)
            m_waiting = 0;
        return {};
    }
    model::Result<void> rewriteStart(std::string_view data) override
    {
        if (!m_file.goToStart() || !m_file.write(data.data(), data.size()))
            return writeFailure(m_path, lastError());
        return {};
    }
    model::Result<void> finish(const FileTimes & times) override
    {
        if (!m_file.setTimes(times) || !m_file.flush())
            return writeFailure(m_path, lastError());
        return {};
    }
private:
    fs::path m_path;
    File m_file;
    uint64_t m_waiting = 0;
};

class DiskReader : public model::FileReader
{
public:
    DiskReader(const fs::path & path, const DiskFileSystem::OpenFile & open) : m_path(path), m_file(path, Open::Read, open),
        m_size(m_file.isOpen() ? m_file.size() : std::nullopt)
    {
    }

    bool isOpen() const
    {
        return m_size.has_value();
    }
    uint64_t size() const override
    {
        return *m_size;
    }
    std::string name() const override
    {
        return toUtf8(m_path.filename());
    }
    model::Result<size_t> read(uint64_t offset, std::span<std::byte> out) const override
    {
        if (offset >= *m_size)
            return 0;
        const size_t wanted = static_cast<size_t>(std::min<uint64_t>(out.size(), *m_size - offset));
        size_t done = 0;
        for (size_t count = 1; done < wanted && count > 0; done += count)
            if (!m_file.readAt(offset + done, out.data() + done, std::min(wanted - done, MOST_AT_ONCE), count))
                return failure("read", m_path, lastError());
        return done;
    }
private:
    fs::path m_path;
    File m_file;
    std::optional<uint64_t> m_size;
};
}

bool DiskFileSystem::exists(const fs::path & file)
{
    std::error_code error;
    return fs::exists(file, error);
}

bool DiskFileSystem::isFolder(const fs::path & path)
{
    std::error_code error;
    return fs::is_directory(path, error);
}

model::Result<uint64_t> DiskFileSystem::size(const fs::path & file)
{
    std::error_code error;
    const uint64_t result = fs::file_size(file, error);
    if (error)
        return failure("read", file, error);
    return result;
}

model::Result<int64_t> DiskFileSystem::modified(const fs::path & file)
{
    std::error_code error;
    const fs::file_time_type time = fs::last_write_time(file, error);
    if (error)
        return failure("read", file, error);
    return time.time_since_epoch().count();
}

model::Result<fs::path> DiskFileSystem::realPath(const fs::path & file)
{
    std::error_code error;
    fs::path result = fs::canonical(file, error);
    if (error)
        return failure("find", file, error);
    return result;
}

model::Result<std::string> DiskFileSystem::read(const fs::path & path, size_t limit)
{
    File file(path, Open::Read, m_open);
    if (!file.isOpen())
        return failure("read", path, lastError());
    std::string result;
    while (result.size() < limit)
    {
        const size_t size = std::min(BLOCK_SIZE, limit - result.size());
        const size_t before = result.size();
        size_t count = 0;
        result.resize(before + size);
        if (!file.read(result.data() + before, size, count))
            return failure("read", path, lastError());
        result.resize(before + count);
        if (count == 0)
            break;
    }
    return result;
}

model::Result<std::unique_ptr<model::FileReader>> DiskFileSystem::open(const fs::path & path)
{
    auto reader = std::make_unique<DiskReader>(path, m_open);
    if (reader->isOpen())
        return reader;
    const std::error_code error = missingWithoutFolder(lastError());
    if (isFolder(path))
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, std::format("{} is a folder", toUtf8(path))});
    return failure("read", path, error);
}

model::Result<void> DiskFileSystem::write(const fs::path & path, std::string_view data)
{
    File file(path, Open::Write, m_open);
    if (!file.isOpen() || !file.write(data.data(), data.size()) || !file.flush())
        return failure("write", path, lastError());
    return {};
}

model::Result<void> DiskFileSystem::replace(const fs::path & from, const fs::path & to)
{
    if (!move(from, to, true))
        return failure("replace", to, lastError());
    return {};
}

model::Result<void> DiskFileSystem::rename(const fs::path & from, const fs::path & to)
{
    if (!move(from, to, false))
        return failure("rename", from, lastError());
    return {};
}

model::Result<void> DiskFileSystem::remove(const fs::path & file)
{
    std::error_code error;
    if (!fs::remove(file, error) && !error)
        error = std::make_error_code(std::errc::no_such_file_or_directory);
    if (error)
        return failure("remove", file, error);
    return {};
}

model::Result<void> DiskFileSystem::createFolders(const fs::path & folder)
{
    std::error_code error;
    fs::create_directories(folder, error);
    if (error)
        return failure("create", folder, error);
    return {};
}

model::Result<void> DiskFileSystem::createFolder(const fs::path & folder)
{
    if (!makeFolder(folder))
        return failure("create", folder, lastError());
    return {};
}

model::Result<void> DiskFileSystem::removeEmptyFolder(const fs::path & folder)
{
    if (isLinkedFolder(folder))
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, toUtf8(folder) + " is only a link to another folder"});
    if (!removeFolder(folder))
        return failure("remove", folder, lastError());
    return {};
}

model::Result<std::vector<fs::path>> DiskFileSystem::fileNames(const fs::path & folder, const fs::path & start)
{
    std::error_code error;
    std::vector<fs::path> result;
    if (!start.empty())
        return namesWithStart(folder, start).transform([&](std::vector<NameInFolder> && names) {
            for (NameInFolder & found : names)
                result.push_back(std::move(found.name));
            return std::move(result);
        });
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        result.push_back(it->path().filename());
    if (error)
        return failure("read", folder, error);
    return result;
}

model::Result<std::vector<fs::path>> DiskFileSystem::folderNames(const fs::path & folder, const fs::path & start)
{
    std::error_code error;
    std::vector<fs::path> result;
    if (!start.empty())
        return namesWithStart(folder, start).transform([&](std::vector<NameInFolder> && names) {
            for (NameInFolder & found : names)
                if (found.is_folder)
                    result.push_back(std::move(found.name));
            return std::move(result);
        });
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::error_code ignored;
        if (it->symlink_status(ignored).type() == fs::file_type::directory)
            result.push_back(it->path().filename());
    }
    if (error)
        return failure("read", folder, error);
    return result;
}

model::Result<std::vector<Subfolder>> DiskFileSystem::subfolders(const fs::path & folder)
{
    return readSubfolders(folder);
}

model::Result<std::vector<ListedFile>> DiskFileSystem::listFiles(const fs::path & folder)
{
    return readFolder(folder);
}

model::Result<void> DiskFileSystem::stream(const fs::path & path, bool from_drive, const DataSink & sink)
{
    File file(path, from_drive ? Open::ReadFromDrive : Open::Read, m_open);
    if (!file.isOpen())
        return failure("read", path, lastError());
    const Block block = makeBlock();
    for (size_t count = 0;;)
    {
        if (!file.read(block.get(), COPY_BLOCK, count))
            return failure("read", path, lastError());
        if (count == 0)
            return {};
        if (auto taken = sink({block.get(), count}); !taken)
            return taken;
    }
}

model::Result<std::unique_ptr<NewFile>> DiskFileSystem::createFile(const fs::path & path)
{
    auto file = std::make_unique<DiskFile>(path, m_open);
    if (!file->isOpen())
        return writeFailure(path, missingWithoutFolder(lastError()));
    return file;
}

model::Result<bool> DiskFileSystem::isSameDrive(const fs::path & file, const fs::path & folder)
{
    uint64_t first = 0, second = 0;
    if (!readDrive(file, first))
        return failure("read", file, lastError());
    if (!readDrive(folder, second))
        return failure("read", folder, lastError());
    return first == second && file.root_name() == folder.root_name();
}

model::Result<void> DiskFileSystem::canRecycle(const fs::path & file)
{
    return canRecycleFile(file);
}

model::Result<fs::path> DiskFileSystem::recycle(const fs::path & file)
{
    return recycleFile(file);
}

model::Result<uint64_t> DiskFileSystem::freeSpace(const fs::path & folder)
{
    std::error_code error;
    const fs::space_info space = fs::space(folder, error);
    if (error)
        return failure("read", folder, error);
    return space.available;
}

model::Result<FileStamp> DiskFileSystem::stamp(const fs::path & path)
{
    File file(path, Open::Read, m_open);
    const auto stamp = file.isOpen() ? file.stamp() : std::nullopt;
    if (!stamp)
        return failure("read", path, lastError());
    return *stamp;
}

fs::path FileSystem::temporaryName(const fs::path & file) const
{
    std::random_device random;
    return fs::path(file) += std::format(".{:08x}{:08x}.tmp", random(), random());
}

model::Result<FileStamp> DiskFileSystem::copy(const fs::path & path, const fs::path & new_path, const CopyProgress & progress)
{
    File from(path, Open::ReadLocked, m_open);
    const auto stamp = from.isOpen() ? from.stamp() : std::nullopt;
    if (!stamp)
        return failure("read", path, lastError());
    File to(new_path, Open::WriteNew, m_open);
    if (!to.isOpen())
        return failure("write", new_path, lastError());
    const Block block = makeBlock();
    uint64_t waiting = 0;
    for (size_t count = 0;;)
    {
        if (!from.read(block.get(), COPY_BLOCK, count))
            return failure("read", path, lastError());
        if (count == 0)
            break;
        if (!to.write(block.get(), count) || ((waiting += count) >= FLUSH_EVERY && !to.flush()))
            return failure("write", new_path, lastError());
        if (waiting >= FLUSH_EVERY)
            waiting = 0;
        if (!progress(count))
            return cancelled();
    }
    if (!to.takeTimes(from) || !to.flush())
        return failure("write", new_path, lastError());
    if (from.stamp() != stamp)
        return failure("copy", path, std::make_error_code(std::errc::device_or_resource_busy));
    return *stamp;
}

model::Result<uint64_t> DiskFileSystem::countEqual(const fs::path & path, const fs::path & copy, const CopyProgress & progress)
{
    File first(path, Open::Read, m_open), second(copy, Open::ReadFromDrive, m_open);
    if (!first.isOpen())
        return failure("read", path, lastError());
    if (!second.isOpen())
        return failure("read", copy, lastError());
    const Block block = makeBlock(), other = makeBlock();
    for (uint64_t equal = 0;;)
    {
        size_t count = 0, other_count = 0;
        if (!second.read(other.get(), COPY_BLOCK, other_count))
            return failure("read", copy, lastError());
        for (size_t part = 1; part > 0 && count < other_count; count += part)
            if (!first.read(block.get() + count, other_count - count, part))
                return failure("read", path, lastError());
        const size_t same = std::mismatch(block.get(), block.get() + count, other.get(), other.get() + other_count).first -
            block.get();
        equal += same;
        if (same < other_count || other_count == 0)
            return equal;
        if (!progress(same))
            return cancelled();
    }
}

std::vector<LeftFile> DiskFileSystem::removeCopied(const std::vector<VerifiedCopy> & copies)
{
    std::vector<LastLook> originals;
    originals.reserve(copies.size());
    std::optional<std::string> problem;
    for (const VerifiedCopy & copy : copies)
    {
        originals.emplace_back(copy.original());
        const auto now = originals.back().stamp();
        if (!now)
            problem = failure("remove", copy.original(), lastError()).error().message;
        else if (*now != copy.originalStamp())
            problem = toUtf8(copy.original()) + " has changed since it was copied";
        else if (stamp(copy.copy()) != copy.copyStamp())
            problem = toUtf8(copy.copy()) + " is not there any more or has changed";
        if (problem)
            break;
    }
    std::vector<LeftFile> left;
    for (size_t i = 0; i < copies.size(); ++i)
    {
        const fs::path & file = copies[i].original();
        std::string reason = problem.value_or("");
        if (!problem && !originals[i].remove(file))
            reason = failure("remove", file, lastError()).error().message;
        if (reason.empty() && exists(file))
            reason = "the system keeps it until another program closes it";
        if (reason.empty())
            continue;
        left.push_back({file, reason, true});
        if (i == 0)
            problem = reason;
    }
    return left;
}

model::OpenFile opener(std::shared_ptr<FileSystem> files)
{
    return [files = std::move(files)](const fs::path & file) { return files->open(file); };
}

model::Result<void> writeNewFile(FileSystem & files, const fs::path & file, std::string_view data)
{
    fs::path temporary = file;
    temporary += ".tmp";
    auto result = files.write(temporary, data);
    if (result)
        result = files.rename(temporary, file);
    if (!result)
        static_cast<void>(files.remove(temporary));
    return result;
}

model::Result<void> writeInOneStep(FileSystem & files, const fs::path & file, std::string_view data)
{
    fs::path temporary = file;
    temporary += ".tmp";
    auto result = files.write(temporary, data);
    if (result)
    {
        result = replaceFile(files, temporary, file);
        if (!result)
            result.error().code = model::ErrorCode::IoFailure;
    }
    if (!result)
        static_cast<void>(files.remove(temporary));
    return result;
}

fs::path applicationDataFolder()
{
#ifdef _WIN32
    const wchar_t * data = _wgetenv(L"LOCALAPPDATA");
    const fs::path folder = data ? fs::path(data) : fs::temp_directory_path();
#else
    const char * data = std::getenv("XDG_DATA_HOME");
    const char * home = std::getenv("HOME");
    const fs::path folder = data && fs::path(data).is_absolute() ? fs::path(data) : home ? fs::path(home) / ".local" / "share" : fs::temp_directory_path();
#endif
    return folder / model::PROGRAM_NAME;
}

std::string toUtf8(const fs::path & path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}
}
