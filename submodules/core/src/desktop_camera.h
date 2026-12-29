#pragma once

#include <filesystem>
#include <string>
#include <model/error.h>

namespace core
{
/// Whether gvfs shows a camera or phone there. Opening a file there can take seconds, whatever is read of it.
bool isDesktopCamera(const std::filesystem::path & folder);
/// The small JPEG that the camera has for a file.
model::Result<std::string> readDesktopThumbnail(const std::filesystem::path & file);
}
