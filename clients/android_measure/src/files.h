#pragma once

#include <filesystem>

namespace measure
{
/// Tries what PixelLight does with files, in a new folder inside the first one, and moves some of them to the second one.
/// Everything it made is removed at the end.
void files(const std::filesystem::path & shared, const std::filesystem::path & own);
/// Times for a folder with so many photos.
void folder(int count, const std::filesystem::path & parent);
/// Shows what changed in a folder while another program writes there.
void watch(double seconds, const std::filesystem::path & folder);
}
