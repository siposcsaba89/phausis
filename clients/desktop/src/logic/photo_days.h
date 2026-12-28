#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <logic/photo_order.h>
#include <logic/texts.h>

namespace desktop
{
/// Photos in the grid that follow each other and are from the same day of the camera's clock.
struct PhotoDay
{
    std::chrono::local_days day;
    int first = 0; /// its place in the grid
    int count = 0;
    std::string folder; /// the only one they come from. Empty when there are several, when it is the shown one, or when its name is only a date
    int hidden = 0; /// more photos of the day, in closed groups

    bool operator==(const PhotoDay &) const = default;
};

/// The function gives the photo at a place. The shown folder can be empty.
std::vector<PhotoDay> daysOf(int count, const std::function<const ListedFile &(int)> & photo_at, const std::filesystem::path & shown_folder);

/// With the day of the week.
std::string dayTitle(const Texts & texts, std::chrono::local_days day);
}
