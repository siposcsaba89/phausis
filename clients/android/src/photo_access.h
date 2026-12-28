#pragma once

#include <filesystem>
#include <optional>

namespace android_app
{
/// Lets the user pick a folder with photos or allow all files, and returns when that is done. Gives the picked folder. Does nothing
/// when there is a picked folder or the permission for all files already.
std::optional<std::filesystem::path> askForPhotos();
}
