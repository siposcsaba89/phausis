#pragma once

#include <span>
#include <vector>
#include <CVLight/detail.h>
#include <color/levels.h>
#include <model/photo.h>

namespace render
{
/// From the photo, else from the ISO and the size of a pixel.
model::SensorNoise sensorNoise(const model::PhotoInfo & photo);
/// The same, for values up to the white of these levels, which can be below the one of the file.
model::SensorNoise noiseUpTo(const color::EvenLevels & levels, const model::PhotoInfo & photo);
/// From a noise profile, or because the figures were measured with this camera. Otherwise they are an estimate.
bool isNoiseKnown(const model::PhotoInfo & photo);
float isoOf(const model::PhotoInfo & photo);

/// Flat areas with artificial noise, the same in every call. What the demosaic makes of them shows how the noise of the
/// photo looks after it.
struct NoisePatches
{
    static constexpr int32_t SIDE = 1024;

    std::vector<float> mosaic; /// SIDE x SIDE raw values
};
/// For cvl::DemosaicSettings. Noise makes the mean after a root too dark, so the curve gets straight with it.
float demosaicCurve(const model::SensorNoise & noise);
NoisePatches noisePatches(const model::SensorNoise & noise, const std::array<float, 3> & multipliers, const color::MosaicInfo & mosaic);
/// The colours have four channels.
cvl::DetailNoise measureNoise(std::span<const float> demosaiced, const model::SensorNoise & noise, const std::array<float, 3> & multipliers);
}
