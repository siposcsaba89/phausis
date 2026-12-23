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
    GpuFailure,
    Replaced, /// a newer request for the same view took its place
    Cancelled
};

struct Error
{
    ErrorCode code;
    std::string message;
};

template <typename T>
using Result = std::expected<T, Error>;
}
