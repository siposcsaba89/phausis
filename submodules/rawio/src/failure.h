#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <model/error.h>
#include <model/file_reader.h>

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

std::string toUtf8(const std::filesystem::path & path);
/// Both throw a Failure. As in the reader, fewer bytes than asked mean the end of the file.
std::unique_ptr<model::FileReader> openForReading(const model::OpenFile & open, const std::filesystem::path & path);
size_t readPiece(const model::FileReader & file, uint64_t offset, std::span<std::byte> out);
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
