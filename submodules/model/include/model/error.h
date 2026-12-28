#pragma once

#include <expected>
#include <string>

namespace model
{
enum class ErrorCode
{
    NotFound,
    Unsupported,
    Corrupt,
    ProfileMissing,
    InvalidValue,
    StaleRevision, /// the image has changed since the client saw it
    ReadOnly,
    IoFailure,
    AccessDenied,
    AlreadyExists,
    NotEmpty, /// a folder with files or other folders in it
    GpuFailure,
    Busy, /// the photo or the file is in use, later it can succeed
    Replaced, /// a newer request for the same view took its place
    Cancelled,
    Disconnected, /// the camera or the card with the file is gone, and may come back
    OutOfMemory
};

struct Error
{
    ErrorCode code;
    std::string message;
};

template <typename T>
using Result = std::expected<T, Error>;
}
