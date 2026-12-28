#pragma once

#include <chrono>
#include <functional>
#include <string_view>
#include <vector>
#include <logic/photo_order.h>

namespace desktop
{
/// What decides whether a photo belongs to a burst.
struct BurstPhoto
{
    int photo = 0;
    std::chrono::local_seconds time;
    std::string_view camera;
    PathText folder;
};

/// At least three photos of one camera and one folder, each at most this time after the one before, all on one day. The photos are in the order of
/// their time, upwards or downwards, and those of a burst stay in it. Others can be between them.
std::vector<std::vector<int>> burstsOf(const std::vector<BurstPhoto> & photos, std::chrono::seconds longest_pause);

/// The one that stands for the others: a picked one, then the most stars, then the sharpest, then the earliest.
int bestOf(const std::vector<int> & photos, const std::function<const ListedFile &(int)> & file_of);

/// The first one with the highest sharpness, or -1 when it is known for fewer than two.
int sharpestOf(const std::vector<int> & photos, const std::function<const ListedFile &(int)> & file_of);
}
