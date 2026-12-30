#pragma once

#include <color/levels.h>
#include <color/sensor.h>
#include <model/photo.h>

namespace render
{
/// Measures the noise in the flattest places of the green pixels of a Bayer sensor, for values from black to white as 0 to 1.
/// Fine texture looks like noise, so it is only as good as this estimate at low ISO speeds, where it returns the estimate.
model::SensorNoise measuredNoise(const color::SampleReader & samples, const color::MosaicInfo & mosaic, const color::Rect2i & area,
    float iso, const model::SensorNoise & estimate);
}
