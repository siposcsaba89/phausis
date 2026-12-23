#include "file_writer.h"

#include <algorithm>
#include <format>
#include <random>
#include <system_error>
#include "failure.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rawio
{
namespace
{
#ifdef _WIN32
[[noreturn]] void throwSystemError()
{
    const DWORD error = GetLastError();
    switch (error)
    {
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        throwAlreadyExists();
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        throw Failure(model::ErrorCode::NotFound, "the folder does not exist");
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT:
    case ERROR_NETWORK_ACCESS_DENIED:
        throw Failure(model::ErrorCode::AccessDenied, "no permission to write the file");
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        throw Failure(model::ErrorCode::IoFailure, "the disk is full");
    default:
        throw Failure(model::ErrorCode::IoFailure, std::format("cannot write the file (system error {})", error));
    }
}

void writeNew(const fs::path & file, std::span<const std::byte> data)
{
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throwSystemError();
    bool ok = true;
    while (ok && !data.empty())
    {
        const DWORD size = DWORD(std::min<size_t>(data.size(), 1 << 24));
        DWORD written = 0;
        ok = WriteFile(handle, data.data(), size, &written, nullptr) && written == size;
        data = data.subspan(written);
    }
    ok = ok && FlushFileBuffers(handle);
    const DWORD error = GetLastError();
    CloseHandle(handle);
    SetLastError(error);
    if (!ok)
        throwSystemError();
}

void giveName(const fs::path & from, const fs::path & to, model::ExistingFile existing)
{
    const DWORD replace = existing == model::ExistingFile::Replace ? MOVEFILE_REPLACE_EXISTING : 0;
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH | replace))
        throwSystemError();
}
#else
[[noreturn]] void throwSystemError()
{
    const int error = errno;
    switch (error)
    {
    case EEXIST:
        throwAlreadyExists();
    case ENOENT:
    case ENOTDIR:
        throw Failure(model::ErrorCode::NotFound, "the folder does not exist");
    case EACCES:
    case EPERM:
    case EROFS:
        throw Failure(model::ErrorCode::AccessDenied, "no permission to write the file");
    case ENOSPC:
        throw Failure(model::ErrorCode::IoFailure, "the disk is full");
    default:
        throw Failure(model::ErrorCode::IoFailure, std::format("cannot write the file (system error {})", error));
    }
}

void writeNew(const fs::path & file, std::span<const std::byte> data)
{
    const int handle = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (handle < 0)
        throwSystemError();
    bool ok = true;
    while (ok && !data.empty())
    {
        const ssize_t written = ::write(handle, data.data(), data.size());
        ok = written >= 0;
        if (ok)
            data = data.subspan(size_t(written));
    }
    ok = ok && ::fsync(handle) == 0;
    const int error = errno;
    ::close(handle);
    errno = error;
    if (!ok)
        throwSystemError();
}

void giveName(const fs::path & from, const fs::path & to, model::ExistingFile existing)
{
    if (existing == model::ExistingFile::Replace)
    {
        if (::rename(from.c_str(), to.c_str()) != 0)
            throwSystemError();
        return;
    }
    if (::link(from.c_str(), to.c_str()) != 0)
        throwSystemError();
    ::unlink(from.c_str());
}
#endif
}

void throwAlreadyExists()
{
    throw Failure(model::ErrorCode::AlreadyExists, "a file with this name already exists");
}

void writeFile(const fs::path & file, std::span<const std::byte> data, model::ExistingFile existing)
{
    std::random_device random;
    fs::path temporary = file;
    temporary += std::format(".{:08x}{:08x}.tmp", random(), random());
    try
    {
        writeNew(temporary, data);
        giveName(temporary, file, existing);
    }
    catch (...)
    {
        std::error_code error;
        fs::remove(temporary, error);
        throw;
    }
}
}
