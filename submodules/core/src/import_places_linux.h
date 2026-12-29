#pragma once

#include <filesystem>
#include <istream>
#include <set>
#include <vector>
#include "core/import_places.h"

namespace core
{
/// From the text of /proc/self/mountinfo and the folder /sys.
std::vector<ImportPlace> cardsAmong(std::istream & mounts, const std::filesystem::path & system);
/// Cameras that the desktop shows as folders (gvfs).
std::vector<ImportPlace> camerasAmong(const std::filesystem::path & desktop_mounts);
/// The device files of the cameras on USB, from the folder /sys.
std::set<std::filesystem::path> camerasOnUsb(const std::filesystem::path & system);
}
