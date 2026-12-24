#pragma once

#include <filesystem>

namespace logging
{
void catchCrashes(const std::filesystem::path & log);
/// How many crash files are kept, of all programs together.
inline constexpr size_t MOST_CRASHES = 5;
}
