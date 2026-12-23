#pragma once

#include <filesystem>

namespace core
{
/// The path of a copy that has no final name yet. No program knows the ending, and no two copies get the same path.
std::filesystem::path temporaryCopy(const std::filesystem::path & folder, const std::filesystem::path & file_name);
/// A copy of a file with this name that an earlier run of the program has left.
bool isOldCopy(const std::filesystem::path & name, const std::filesystem::path & file_name);
}
