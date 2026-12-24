#include "spot_plan.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace render
{
namespace
{
using cvl::Retouch;
using Spot = Retouch::Spot;

constexpr float SMALLEST_RADIUS = 1.0f;
constexpr float ROUNDING = 2.0f; /// of two boxes to whole pixels

/// The boxes around them, because a whole box is saved and put back.
bool overlap(float x, float y, float reach, const Spot & changed)
{
    const float distance = reach + Retouch::reach(changed.radius) + ROUNDING;
    return std::max(std::abs(x - changed.x), std::abs(y - changed.y)) < distance;
}

bool usesSourceIn(const Spot & spot, const Spot & changed)
{
    return overlap(spot.x + float(spot.across), spot.y + float(spot.down), Retouch::border(spot.radius), changed);
}

bool reads(const Spot & spot, const Spot & changed)
{
    return overlap(spot.x, spot.y, Retouch::border(spot.radius), changed) || usesSourceIn(spot, changed);
}

SpotGroup inOrder(SpotGroup waiting)
{
    SpotGroup ordered;
    while (!waiting.empty())
    {
        auto next = std::ranges::find_if(waiting, [&](const Spot & spot) {
            return std::ranges::none_of(waiting, [&](const Spot & other) { return &other != &spot && usesSourceIn(spot, other); });
        });
        if (next == waiting.end())
            next = waiting.begin();
        ordered.push_back(*next);
        waiting.erase(next);
    }
    return ordered;
}
}

Spot placeSpot(const model::Spot & spot, model::Size photo)
{
    const float width = float(photo.width), height = float(photo.height);
    return {spot.centre.x * width, spot.centre.y * height, std::max(spot.radius * width, SMALLEST_RADIUS),
        int32_t(std::lround((spot.source.x - spot.centre.x) * width)), int32_t(std::lround((spot.source.y - spot.centre.y) * height))};
}

std::vector<SpotGroup> planSpots(const model::Spots & spots, model::Size photo)
{
    std::vector<SpotGroup> groups;
    for (const model::Spot & spot : spots)
    {
        SpotGroup joined;
        const Spot placed = placeSpot(spot, photo);
        std::erase_if(groups, [&](const SpotGroup & group) {
            if (std::ranges::none_of(group, [&](const Spot & other) { return reads(placed, other) || reads(other, placed); }))
                return false;
            joined.insert(joined.end(), group.begin(), group.end());
            return true;
        });
        joined.push_back(placed);
        groups.push_back(std::move(joined));
    }
    for (SpotGroup & group : groups)
        group = inOrder(std::move(group));
    return groups;
}
}
