#include "file_writer.h"

#include <algorithm>
#include <format>
#include <random>
#include <system_error>
#include <utility>
#include "failure.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rawio
{
namespace
{
const intptr_t CLOSED = -1;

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

intptr_t createNew(const fs::path & file)
{
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throwSystemError();
    return reinterpret_cast<intptr_t>(handle);
}

void append(intptr_t handle, std::span<const std::byte> data)
{
    while (!data.empty())
    {
        const DWORD size = DWORD(std::min<size_t>(data.size(), 1 << 24));
        DWORD written = 0;
        if (!WriteFile(reinterpret_cast<HANDLE>(handle), data.data(), size, &written, nullptr))
            throwSystemError();
        if (written != size)
        {
            SetLastError(ERROR_DISK_FULL);
            throwSystemError();
        }
        data = data.subspan(written);
    }
}

void goToStart(intptr_t handle)
{
    if (!SetFilePointerEx(reinterpret_cast<HANDLE>(handle), {}, nullptr, FILE_BEGIN))
        throwSystemError();
}

void flush(intptr_t handle)
{
    if (!FlushFileBuffers(reinterpret_cast<HANDLE>(handle)))
        throwSystemError();
}

void closeHandle(intptr_t handle)
{
    CloseHandle(reinterpret_cast<HANDLE>(handle));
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

intptr_t createNew(const fs::path & file)
{
    const int handle = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (handle < 0)
        throwSystemError();
    return handle;
}

void append(intptr_t handle, std::span<const std::byte> data)
{
    while (!data.empty())
    {
        const ssize_t written = ::write(int(handle), data.data(), data.size());
        if (written < 0)
            throwSystemError();
        data = data.subspan(size_t(written));
    }
}

void goToStart(intptr_t handle)
{
    if (::lseek(int(handle), 0, SEEK_SET) != 0)
        throwSystemError();
}

void flush(intptr_t handle)
{
    if (::fsync(int(handle)) != 0)
        throwSystemError();
}

void closeHandle(intptr_t handle)
{
    ::close(int(handle));
}

void giveName(const fs::path & from, const fs::path & to, model::ExistingFile existing)
{
    if (existing == model::ExistingFile::Replace)
    {
        if (::rename(from.c_str(), to.c_str()) != 0)
            throwSystemError();
        return;
    }
#ifdef RENAME_NOREPLACE
    if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0)
        return;
    if (errno != EINVAL && errno != ENOSYS)
        throwSystemError();
#endif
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

NewFile::NewFile(fs::path target) : m_target(std::move(target)), m_temporary(m_target), m_handle(CLOSED)
{
    std::random_device random;
    m_temporary += std::format(".{:08x}{:08x}.tmp", random(), random());
    m_handle = createNew(m_temporary);
}

NewFile::~NewFile()
{
    close();
    std::error_code error;
    if (!m_temporary.empty())
        fs::remove(m_temporary, error);
}

void NewFile::write(std::span<const std::byte> data)
{
    append(m_handle, data);
}

void NewFile::rewriteStart(std::span<const std::byte> data)
{
    goToStart(m_handle);
    append(m_handle, data);
}

void NewFile::finish(model::ExistingFile existing)
{
    flush(m_handle);
    close();
    giveName(m_temporary, m_target, existing);
    m_temporary.clear();
}

void NewFile::close()
{
    if (m_handle != CLOSED)
        closeHandle(std::exchange(m_handle, CLOSED));
}

void writeFile(const fs::path & file, std::span<const std::byte> data, model::ExistingFile existing)
{
    NewFile output(file);
    output.write(data);
    output.finish(existing);
}
}
