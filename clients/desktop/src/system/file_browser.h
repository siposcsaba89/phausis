#pragma once

#include <filesystem>

namespace desktop::system
{
/// Without one nothing should offer the functions below.
bool hasFileBrowser();
/// In the Explorer of Windows, or in the file manager of the desktop on Linux. They can block for a long time.
void showFile(const std::filesystem::path & file);
void showFolder(const std::filesystem::path & folder);
}
