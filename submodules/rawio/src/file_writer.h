#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <type_traits>
#include <utility>
#include <model/file_writer.h>

namespace rawio
{
[[noreturn]] void throwWriteFailure(const model::Error & error);

/// The value of a step of writing. Throws a Failure when there is none.
template <typename T>
T written(model::Result<T> result)
{
    if (!result)
        throwWriteFailure(result.error());
    if constexpr (!std::is_void_v<T>)
        return std::move(*result);
}

void writeFile(const model::SaveFile & save, const std::filesystem::path & file, std::span<const std::byte> data,
    model::ExistingFile existing);
}
