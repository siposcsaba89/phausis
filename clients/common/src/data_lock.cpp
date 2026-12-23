#include "common/data_lock.h"

#include <string>
#include <system_error>
#include <utility>
#ifdef _WIN32
#include <Windows.h>
#else
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace common
{
namespace
{
std::unexpected<model::Error> alreadyRunning()
{
    return std::unexpected(model::Error{model::ErrorCode::AccessDenied, std::string(ALREADY_RUNNING)});
}

std::unexpected<model::Error> cannotLock(const fs::path & file)
{
    return std::unexpected(model::Error{model::ErrorCode::IoFailure, "cannot lock " + core::toUtf8(file)});
}
}

DataLock::DataLock(std::shared_ptr<void> file) : m_file(std::move(file))
{
}

model::Result<DataLock> DataLock::take(const fs::path & folder, const char * file_name)
{
    std::error_code error;
    fs::create_directories(folder, error);
    const fs::path path = folder / file_name;
#ifdef _WIN32
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return cannotLock(path);
    std::shared_ptr<void> file(handle, CloseHandle);
    OVERLAPPED start{};
    if (!LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &start))
        return GetLastError() == ERROR_LOCK_VIOLATION ? alreadyRunning() : cannotLock(path);
#else
    const int handle = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (handle < 0)
        return cannotLock(path);
    std::shared_ptr<void> file(new int(handle), [](void * data) {
        const std::unique_ptr<int> handle(static_cast<int *>(data));
        ::close(*handle);
    });
    if (::flock(handle, LOCK_EX | LOCK_NB) != 0)
        return errno == EWOULDBLOCK ? alreadyRunning() : cannotLock(path);
#endif
    return DataLock(std::move(file));
}
}
