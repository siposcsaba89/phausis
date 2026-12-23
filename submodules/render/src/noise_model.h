#pragma once

#include <span>
#include <vector>
#include <CVLight/detail.h>
#include <model/photo.h>

namespace render
{
/// From the photo, else from the ISO.
model::SensorNoise sensorNoise(const model::PhotoInfo & photo);
float isoOf(const model::PhotoInfo & photo);

/// Flat areas with artificial noise, the same in every call. What the demosaic makes of them shows how the noise of the
/// photo looks after it.
struct NoisePatches
{
    static constexpr int32_t SIDE = 1024;

    std::vector<float> mosaic; /// SIDE x SIDE raw values
};
NoisePatches noisePatches(const model::SensorNoise & noise, const std::array<float, 3> & multipliers, color::MosaicInfo::Pattern pattern);
/// The colours have four channels.
cvl::DetailNoise measureNoise(std::span<const float> demosaiced, const model::SensorNoise & noise, const std::array<float, 3> & multipliers);
}
