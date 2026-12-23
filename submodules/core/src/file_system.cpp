#include "core/file_system.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <system_error>
#include <utility>
#include "recycle_bin.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t BLOCK_SIZE = 1 << 16;

std::unexpected<model::Error> failure(const char * action, const fs::path & file, const std::error_code & error)
{
    model::ErrorCode code = model::ErrorCode::IoFailure;
    if (error == std::errc::no_such_file_or_directory)
        code = model::ErrorCode::NotFound;
    else if (error == std::errc::permission_denied || error == std::errc::read_only_file_system)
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

#ifdef _WIN32
std::error_code lastError()
{
    const DWORD error = GetLastError();
    if (error == ERROR_WRITE_PROTECT || error == ERROR_NETWORK_ACCESS_DENIED)
        return std::make_error_code(std::errc::permission_denied);
    if (error == ERROR_SHARING_VIOLATION)
        return std::make_error_code(std::errc::device_or_resource_busy);
    return std::error_code(static_cast<int>(error), std::system_category());
}

class File
{
public:
    File(const fs::path & path, bool write) :
        m_handle(CreateFileW(path.c_str(), write ? GENERIC_WRITE : GENERIC_READ,
            write ? 0 : FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
    {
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
    bool write(const char * data, size_t size)
    {
        DWORD count = 0;
        return WriteFile(m_handle, data, static_cast<DWORD>(size), &count, nullptr) && count == size;
    }
    bool flush()
    {
        return FlushFileBuffers(m_handle);
    }
private:
    HANDLE m_handle;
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

class File
{
public:
    File(const fs::path & path, bool write) :
        m_file(::open(path.c_str(), write ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0666))
    {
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
    bool flush()
    {
        return ::fsync(m_file) == 0;
    }
private:
    int m_file;
};

bool move(const fs::path & from, const fs::path & to, bool replace)
{
    std::error_code error;
    if (!replace && fs::exists(to, error))
    {
        errno = EEXIST;
        return false;
    }
    if (::rename(from.c_str(), to.c_str()) != 0)
        return false;
    File folder(to.parent_path(), false);
    if (folder.isOpen())
        folder.flush();
    return true;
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
}

bool DiskFileSystem::exists(const fs::path & file)
{
    std::error_code error;
    return fs::exists(file, error);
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
    File file(path, false);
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

model::Result<void> DiskFileSystem::write(const fs::path & path, std::string_view data)
{
    File file(path, true);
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

model::Result<std::vector<fs::path>> DiskFileSystem::fileNames(const fs::path & folder)
{
    std::error_code error;
    std::vector<fs::path> result;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        result.push_back(it->path().filename());
    if (error)
        return failure("read", folder, error);
    return result;
}

model::Result<std::vector<fs::path>> DiskFileSystem::folderNames(const fs::path & folder)
{
    std::error_code error;
    std::vector<fs::path> result;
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
        result = files.replace(temporary, file);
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
    const fs::path folder = data ? fs::path(data) : home ? fs::path(home) / ".local" / "share" : fs::temp_directory_path();
#endif
    return folder / "PixelLight";
}

std::string toUtf8(const fs::path & path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}
}
