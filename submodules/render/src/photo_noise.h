#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <CVLight/detail.h>
#include <color/sensor.h>
#include <model/photo.h>

namespace render
{
/// A photo with three values for each pixel, up to 65535.
struct ColourSamples
{
    std::span<const uint16_t> values;
    int32_t per_row; /// pixels
    color::Rect2i area;
};

/// Measures the noise in the flattest places of the photo. Its pixels depend on each other, because the camera has already
/// demosaiced it, so neither a model of the sensor nor a noise profile tells how coarse it is. A noise profile only limits
/// what is taken for noise.
cvl::DetailNoise measureNoise(const ColourSamples & samples, const std::array<float, 3> & multipliers,
    const std::optional<model::SensorNoise> & profile);
}
