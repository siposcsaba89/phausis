#pragma once

#include <filesystem>
#include <model/error.h>

namespace core
{
/// See FileSystem.
model::Result<void> canRecycleFile(const std::filesystem::path & file);
model::Result<std::filesystem::path> recycleFile(const std::filesystem::path & file);
}
