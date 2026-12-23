#include "failure.h"

#include <cerrno>
#include <new>
#include <system_error>

#ifdef _WIN32
#include <share.h>
#include <stdlib.h>
#endif

namespace rawio
{
namespace
{
#ifdef _WIN32
const unsigned long SHARING_VIOLATION = 32;
#endif

[[noreturn]] void throwOpenFailure(const std::filesystem::path & path)
{
    int reason = errno;
#ifdef _WIN32
    if (_doserrno == SHARING_VIOLATION)
        reason = EBUSY;
#endif
    std::error_code error;
    if (std::filesystem::is_directory(path, error))
        throw Failure(model::ErrorCode::Unsupported, "this is a folder");
    if (reason == ENOENT || reason == ENOTDIR)
        throw Failure(model::ErrorCode::NotFound, "the file does not exist");
    if (reason == EACCES || reason == EPERM)
        throw Failure(model::ErrorCode::AccessDenied, "no permission to read the file");
    throw Failure(model::ErrorCode::IoFailure, "cannot open the file");
}
}

std::string toUtf8(const std::filesystem::path & path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

FilePtr openForReading(const std::filesystem::path & path)
{
#ifdef _WIN32
    FilePtr file(_wfsopen(path.c_str(), L"rb", _SH_DENYNO));
#else
    FilePtr file(std::fopen(path.c_str(), "rb"));
#endif
    std::error_code error;
    if (!file || std::filesystem::is_directory(path, error))
        throwOpenFailure(path);
    return file;
}

model::Error currentError(const std::filesystem::path & file)
{
    model::Error error{model::ErrorCode::Corrupt, "unknown error"};
    try
    {
        throw;
    }
    catch (const Failure & e)
    {
        error = {e.code(), e.what()};
    }
    catch (const std::bad_alloc &)
    {
        error = {model::ErrorCode::IoFailure, "not enough memory"};
    }
    catch (const std::exception & e)
    {
        error = {model::ErrorCode::Corrupt, e.what()};
    }
    catch (...)
    {
    }
    if (!file.empty())
        error.message = toUtf8(file.filename()) + ": " + error.message;
    return error;
}
}
