#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <color/lens.h>
#include <model/photo.h>

namespace render
{
/// Finds how far red and blue are shifted away from green, along the edges in the photo. Empty when the photo has too few
/// edges, or when its halves do not agree.
std::optional<color::Fringes> measureFringes(const model::SensorInfo & sensor, std::span<const std::byte> samples);
}
