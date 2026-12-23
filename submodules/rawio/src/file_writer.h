#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <model/image_writer.h>

namespace rawio
{
[[noreturn]] void throwAlreadyExists();
/// Writes a temporary file in the same folder and then gives it the name in one step.
void writeFile(const std::filesystem::path & file, std::span<const std::byte> data, model::ExistingFile existing);
}
