#pragma once

#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <model/error.h>

namespace rawio
{
/// Only inside the module. guarded() turns it into a model::Error.
class Failure : public std::runtime_error
{
public:
    Failure(model::ErrorCode code, const std::string & message) : std::runtime_error(message), m_code(code) {}
    model::ErrorCode code() const { return m_code; }
private:
    model::ErrorCode m_code;
};

struct CloseFile
{
    void operator()(std::FILE * file) const { std::fclose(file); }
};
using FilePtr = std::unique_ptr<std::FILE, CloseFile>;

std::string toUtf8(const std::filesystem::path & path);
FilePtr openForReading(const std::filesystem::path & path);
model::Error currentError(const std::filesystem::path & file);

/// Messages start with the name of the file.
template <typename F>
auto guarded(const std::filesystem::path & file, F function) -> model::Result<decltype(function())>
{
    try
    {
        if constexpr (std::is_void_v<decltype(function())>)
        {
            function();
            return {};
        }
        else
            return function();
    }
    catch (...)
    {
        return std::unexpected(currentError(file));
    }
}
}
