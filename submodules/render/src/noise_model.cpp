#include "noise_model.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <string_view>
#include <color/mosaic.h>
#include <noise_bands.h>

namespace render
{
namespace
{
using Noise = cvl::DetailNoise;

struct MeasuredNoise
{
    float iso;
    model::SensorNoise noise;
};

/// Canon EOS 77D, for a white level of 14338 and a black level of 2048, at ISO 100 of 511. For other cameras without a
/// noise profile it goes by the area of a pixel.
constexpr std::array MEASURED{
    MeasuredNoise{100.0f, {3.9e-5f, 4.0e-8f}},
    MeasuredNoise{800.0f, {3.34e-4f, 9.3e-7f}},
    MeasuredNoise{1600.0f, {5.95e-4f, 2.65e-6f}},
    MeasuredNoise{3200.0f, {1.2e-3f, 7.8e-6f}},
    MeasuredNoise{6400.0f, {2.14e-3f, 2.7e-5f}},
};

struct MeasuredCamera
{
    std::string_view model;
    float range; /// from black to white in the file at most ISO speeds
    model::SensorNoise factors; /// to the figures above, measured on at least ten photos of ISO 800 and more
};

constexpr std::array CAMERAS{
    MeasuredCamera{"Canon EOS 77D", 12290.0f, {1.0f, 1.0f}},
    MeasuredCamera{"DMC-TZ100", 3954.0f, {1.5f, 1.3f}},
};
constexpr float LEAST_RANGE = 0.6f, MOST_RANGE = 1.3f; /// for a file with the values of the camera
constexpr float MEASURED_PITCH = 3.72f;
constexpr float LEAST_NOISE = 0.5f, MOST_NOISE = 4.0f;
/// With fewer pixels the sensor is mostly an old one, whose large pixels have as much noise as the small ones of today.
constexpr int32_t PIXELS_OF_OLD_SENSORS = 15'000'000;
constexpr float UNKNOWN_ISO = 400.0f;

constexpr int32_t SIDE = NoisePatches::SIDE;
constexpr int32_t SMALL_PATCH = 256, LARGE_PATCH = 512;
constexpr int32_t BORDER = 60; /// of a small patch that is not used, because its neighbours reach into it
constexpr std::array<std::array<float, 3>, 8> PATCH_COLOURS{{{0.0f, 0.0f, 0.0f}, {0.3f, 0.3f, 0.3f}, {0.4f, 0.2f, 0.08f},
    {0.1f, 0.3f, 0.1f}, {0.1f, 0.2f, 0.4f}, {0.5f, 0.1f, 0.1f}, {0.05f, 0.05f, 0.05f}, {0.2f, 0.4f, 0.4f}}};
constexpr std::array<float, 2> PATCH_GREYS{0.05f, 0.3f};

float noiseFactor(const model::SensorInfo & sensor)
{
    if (!sensor.pixel_pitch)
        return 1.0f;
    const float ratio = MEASURED_PITCH / *sensor.pixel_pitch;
    const color::Rect2i & area = sensor.linearization.active_area;
    const float least = area.w * area.h < PIXELS_OF_OLD_SENSORS ? 1.0f : LEAST_NOISE;
    return std::clamp(ratio * ratio, least, MOST_NOISE);
}

model::SensorNoise factorsOf(const model::PhotoInfo & photo)
{
    const auto camera = std::ranges::find(CAMERAS, std::string_view(photo.metadata.model), &MeasuredCamera::model);
    if (camera == CAMERAS.end())
    {
        const float factor = noiseFactor(photo.sensor);
        return {factor, factor};
    }
    /// The white level of the 77D is lower at some ISO speeds, such as 320, 640, 1250, 2500 and 5000, but its noise is the same.
    const color::LinearizationInfo & file = photo.sensor.linearization;
    const float share = (file.white_level - file.black_level) / camera->range;
    const float range = share >= LEAST_RANGE && share <= MOST_RANGE ? 1.0f / share : 1.0f;
    return {camera->factors.scale * range, camera->factors.offset * range * range};
}

/// Normal distribution. The one of the standard library gives other numbers with other compilers.
const std::vector<float> & normalNumbers()
{
    static const std::vector<float> numbers = [] {
        std::mt19937 random(20261223);
        const auto uniform = [&] { return (double(random()) + 0.5) / 4294967296.0; };
        std::vector<float> result(size_t(SIDE) * SIDE);
        for (size_t i = 0; i < result.size(); i += 2)
        {
            const double radius = std::sqrt(-2.0 * std::log(uniform()));
            const double angle = 2.0 * std::numbers::pi * uniform();
            result[i] = float(radius * std::cos(angle));
            result[i + 1] = float(radius * std::sin(angle));
        }
        return result;
    }();
    return numbers;
}

std::array<float, 3> colourAt(int32_t x, int32_t y)
{
    if (y < 2 * SMALL_PATCH)
        return PATCH_COLOURS[size_t(y / SMALL_PATCH * 4 + x / SMALL_PATCH)];
    const float grey = PATCH_GREYS[size_t(x / LARGE_PATCH)];
    return {grey, grey, grey};
}

/// Brightness, red - green and blue - green.
std::array<Plane, 3> channelsOf(std::span<const float> colours, const std::array<float, 3> & multipliers, int32_t left, int32_t top, int32_t side)
{
    std::array<Plane, 3> result{Plane(side, side), Plane(side, side), Plane(side, side)};
    for (int32_t y = 0; y < side; ++y)
    {
        for (int32_t x = 0; x < side; ++x)
        {
            const float * colour = &colours[(size_t(top + y) * SIDE + left + x) * 4];
            const float red = colour[0] * multipliers[0], green = colour[1] * multipliers[1], blue = colour[2] * multipliers[2];
            result[0](y, x) = (red + 2.0f * green + blue) / 4.0f;
            result[1](y, x) = red - green;
            result[2](y, x) = blue - green;
        }
    }
    return result;
}

}

float isoOf(const model::PhotoInfo & photo)
{
    return float(photo.metadata.iso.value_or(int32_t(UNKNOWN_ISO)));
}

model::SensorNoise sensorNoise(const model::PhotoInfo & photo)
{
    if (photo.noise)
        return *photo.noise;
    const float iso = isoOf(photo);
    size_t upper = 1;
    while (upper + 1 < MEASURED.size() && MEASURED[upper].iso < iso)
        ++upper;
    const MeasuredNoise & a = MEASURED[upper - 1];
    const MeasuredNoise & b = MEASURED[upper];
    const float share = std::log(iso / a.iso) / std::log(b.iso / a.iso);
    const auto between = [&](float x, float y) { return x * std::pow(y / x, share); };
    const model::SensorNoise factors = factorsOf(photo);
    return {factors.scale * between(a.noise.scale, b.noise.scale), factors.offset * between(a.noise.offset, b.noise.offset)};
}

model::SensorNoise noiseUpTo(const color::EvenLevels & levels, const model::PhotoInfo & photo)
{
    const color::LinearizationInfo & file = photo.sensor.linearization;
    const float share = (levels.white - levels.black) / (file.white_level - color::largestOffset(file.black_offsets) - levels.black);
    const model::SensorNoise noise = sensorNoise(photo);
    return {noise.scale / share, noise.offset / (share * share)};
}

NoisePatches noisePatches(const model::SensorNoise & noise, const std::array<float, 3> & multipliers, const color::MosaicInfo & mosaic)
{
    const std::vector<float> & normal = normalNumbers();
    NoisePatches patches{std::vector<float>(normal.size())};
    for (int32_t y = 0; y < SIDE; ++y)
    {
        for (int32_t x = 0; x < SIDE; ++x)
        {
            const size_t channel = size_t(color::colourAt(mosaic, x, y));
            const float value = colourAt(x, y)[channel] / multipliers[channel];
            const size_t index = size_t(y) * SIDE + x;
            patches.mosaic[index] = value + normal[index] * std::sqrt(noise.scale * value + noise.offset);
        }
    }
    return patches;
}

cvl::DetailNoise measureNoise(std::span<const float> demosaiced, const model::SensorNoise & noise, const std::array<float, 3> & multipliers)
{
    Noise result;
    result.scale = noise.scale;
    result.offset = noise.offset;
    result.multipliers = multipliers;
    result.brightness_offset = noise.offset / noise.scale * (multipliers[0] + multipliers[1] + multipliers[2]) / 3.0f;

    Eigen::Matrix<double, 8, 4> colours;
    std::array<std::array<Eigen::Matrix<double, 8, 1>, Noise::BANDS>, Noise::CHANNELS> variances;
    for (int patch = 0; patch < 8; ++patch)
    {
        const auto & colour = PATCH_COLOURS[size_t(patch)];
        colours.row(patch) << colour[0], colour[1], colour[2], 1.0;
        const auto channels = channelsOf(demosaiced, multipliers, patch % 4 * SMALL_PATCH + 8, patch / 4 * SMALL_PATCH + 8, SMALL_PATCH - 16);
        for (size_t channel = 0; channel < channels.size(); ++channel)
        {
            const auto middle = [](const Plane & plane) {
                return plane.block(BORDER - 8, BORDER - 8, SMALL_PATCH - 2 * BORDER, SMALL_PATCH - 2 * BORDER);
            };
            Plane rest = channels[channel];
            for (size_t band = 0; band + 1 < Noise::BANDS; ++band)
            {
                Plane smooth = smoothed(rest, 1 << band);
                variances[channel][band][patch] = varianceOf(middle(rest - smooth));
                rest = std::move(smooth);
            }
            variances[channel][Noise::BANDS - 1][patch] = varianceOf(middle(rest));
        }
    }
    for (size_t channel = 0; channel < Noise::CHANNELS; ++channel)
        for (size_t band = 0; band < Noise::BANDS; ++band)
            result.bands[channel][band] = fitVariance(colours, variances[channel][band]);

    for (size_t patch = 0; patch < PATCH_GREYS.size(); ++patch)
    {
        Plane plane = channelsOf(demosaiced, multipliers, int32_t(patch) * LARGE_PATCH + 8, 2 * SMALL_PATCH + 8, LARGE_PATCH - 16)[0];
        float variance = 0.0f;
        for (const auto & band : result.bands[0])
            variance += (band[0] + band[1] + band[2]) * PATCH_GREYS[patch] + band[3];
        for (Noise::Coefficients & coefficients : result.coefficients)
        {
            const Noise::Coefficients part = blockVariance(plane);
            for (size_t i = 0; i < part.size(); ++i)
                coefficients[i] += part[i] / variance / float(PATCH_GREYS.size());
            plane = halved(plane);
        }
    }
    return result;
}
}
