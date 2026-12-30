#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <color/lens.h>
#include <model/photo.h>

namespace render
{
/// Demosaicing takes fine detail of red and blue from green, where it is not shifted. This share of the shift on the
/// sensor leaves the least colour on fine and coarse edges, found on finished pictures.
inline constexpr double SHARE_AFTER_DEMOSAICING = 0.75;

/// The whole shift, from measured fringes.
color::Fringes beforeDemosaicing(color::Fringes measured);

/// Finds how far red and blue are shifted away from green, along the edges in the photo. Empty when the photo has too few
/// edges, or when its halves do not agree. The result is for the demosaiced photo.
std::optional<color::Fringes> measureFringes(const model::SensorInfo & sensor, std::span<const std::byte> samples);
}
