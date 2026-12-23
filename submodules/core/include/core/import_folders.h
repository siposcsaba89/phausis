#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>
#include <model/error.h>
#include "core/file_system.h"

namespace core
{
/// The parts are {year}, {month} and {day}. A slash starts a folder inside.
inline constexpr std::string_view DEFAULT_FOLDER_FORMAT = "{year}/{year}_{month}_{day}";

/// The folder of a day, relative to the one with all photos. The error tells what is wrong with the format.
model::Result<std::filesystem::path> folderOf(std::string_view format, std::chrono::year_month_day day);
/// Such as "2020/2020_08_01", or the error.
model::Result<std::string> exampleOf(std::string_view format);

/// The full path for a day, whether it exists or not. When it does not exist but exactly one folder has this name with a
/// space, "_" or "-" and more behind it, such as "2020_08_01 Balaton", it is that one. Only for formats that end with a day.
model::Result<std::filesystem::path> findFolderOf(FileSystem & disk, const std::filesystem::path & root, std::string_view format,
    std::chrono::year_month_day day);
}
