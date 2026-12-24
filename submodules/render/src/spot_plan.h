#pragma once

#include <vector>
#include <CVLight/retouch.h>
#include <model/edit.h>
#include <model/image.h>

namespace render
{
/// Spots that touch each other, in the order in which they have to be repaired. Different groups do not depend on each other.
using SpotGroup = std::vector<cvl::Retouch::Spot>;

cvl::Retouch::Spot placeSpot(const model::Spot & spot, model::Size photo);
std::vector<SpotGroup> planSpots(const model::Spots & spots, model::Size photo);
}
