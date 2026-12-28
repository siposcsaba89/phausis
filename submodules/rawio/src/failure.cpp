#include "failure.h"

#include <new>
#include <utility>

namespace rawio
{
std::string toUtf8(const std::filesystem::path & path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::unique_ptr<model::FileReader> openForReading(const model::OpenFile & open, const std::filesystem::path & path)
{
    auto file = open(path);
    if (file)
        return std::move(*file);
    switch (file.error().code)
    {
    case model::ErrorCode::Unsupported: throw Failure(model::ErrorCode::Unsupported, "this is a folder");
    case model::ErrorCode::NotFound: throw Failure(model::ErrorCode::NotFound, "the file does not exist");
    case model::ErrorCode::AccessDenied: throw Failure(model::ErrorCode::AccessDenied, "no permission to read the file");
    default: throw Failure(model::ErrorCode::IoFailure, "cannot open the file");
    }
}

size_t readPiece(const model::FileReader & file, uint64_t offset, std::span<std::byte> out)
{
    const auto count = file.read(offset, out);
    if (!count)
        throw Failure(model::ErrorCode::IoFailure, "cannot read the file");
    return *count;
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
