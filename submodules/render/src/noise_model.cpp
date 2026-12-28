#include "noise_model.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <Eigen/Dense>
#include <color/mosaic.h>

namespace render
{
namespace
{
using Plane = Eigen::Array<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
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

Plane smoothed(const Plane & input, int32_t step)
{
    const std::array<float, 3> weights{0.375f, 0.25f, 0.0625f};
    const auto mirrored = [](Eigen::Index i, Eigen::Index n) { return i < 0 ? -i : i >= n ? 2 * (n - 1) - i : i; };
    const Eigen::Index rows = input.rows(), columns = input.cols();
    Plane between = input * weights[0];
    for (Eigen::Index y = 0; y < rows; ++y)
        for (int32_t i = 1; i <= 2; ++i)
            between.row(y) += weights[size_t(i)] * (input.row(mirrored(y - i * step, rows)) + input.row(mirrored(y + i * step, rows)));
    Plane output = between * weights[0];
    for (int32_t i = 1; i <= 2; ++i)
    {
        const Eigen::Index far = i * step, inner = columns - 2 * far;
        output.middleCols(far, inner) += weights[size_t(i)] * (between.leftCols(inner) + between.rightCols(inner));
        for (Eigen::Index x = 0; x < far; ++x)
            for (const Eigen::Index place : {x, columns - 1 - x})
                output.col(place) += weights[size_t(i)] * (between.col(mirrored(place - far, columns)) + between.col(mirrored(place + far, columns)));
    }
    return output;
}

float varianceOf(const Plane & plane)
{
    const float mean = plane.mean();
    return (plane - mean).square().mean();
}

/// Least squares of the relative errors, without negative results.
std::array<float, 4> fitVariance(const Eigen::Matrix<double, 8, 4> & colours, const Eigen::Matrix<double, 8, 1> & variances)
{
    const Eigen::Matrix<double, 8, 4> scaled = variances.cwiseInverse().asDiagonal() * colours;
    const Eigen::Matrix<double, 8, 1> ones = Eigen::Matrix<double, 8, 1>::Ones();
    double best_error = ones.squaredNorm();
    Eigen::Vector4d best = Eigen::Vector4d::Zero();
    for (int used = 1; used < 16; ++used)
    {
        Eigen::Matrix<double, 8, Eigen::Dynamic> part(8, std::popcount(unsigned(used)));
        for (int i = 0, column = 0; i < 4; ++i)
            if (used & (1 << i))
                part.col(column++) = scaled.col(i);
        const Eigen::VectorXd solution = part.colPivHouseholderQr().solve(ones);
        const double error = (part * solution - ones).squaredNorm();
        if (solution.minCoeff() < 0.0 || error >= best_error)
            continue;
        best_error = error;
        best.setZero();
        for (int i = 0, column = 0; i < 4; ++i)
            if (used & (1 << i))
                best[i] = solution[column++];
    }
    return {float(best[0]), float(best[1]), float(best[2]), float(best[3])};
}

Noise::Coefficients blockVariance(const Plane & plane)
{
    Eigen::Matrix<float, 8, 8> transform;
    for (int frequency = 0; frequency < 8; ++frequency)
        for (int x = 0; x < 8; ++x)
            transform(frequency, x) = std::sqrt(frequency == 0 ? 0.125f : 0.25f) *
                std::cos(float(2 * x + 1) * float(frequency) * std::numbers::pi_v<float> / 16.0f);
    const float mean = plane.mean();
    Eigen::Array<float, 8, 8> sum = Eigen::Array<float, 8, 8>::Zero();
    int count = 0;
    for (const int top : {0, 3})
        for (const int left : {0, 5})
            for (Eigen::Index y = top; y + 8 <= plane.rows(); y += 8)
                for (Eigen::Index x = left; x + 8 <= plane.cols(); x += 8, ++count)
                {
                    const Eigen::Matrix<float, 8, 8> block = (plane.block<8, 8>(y, x) - mean).matrix();
                    sum += (transform * block * transform.transpose()).array().square();
                }
    Noise::Coefficients result;
    for (int horizontal = 0; horizontal < 8; ++horizontal)
        for (int vertical = 0; vertical < 8; ++vertical)
            result[size_t(horizontal * 8 + vertical)] = sum(vertical, horizontal) / float(count);
    return result;
}

Plane halved(const Plane & plane)
{
    Plane result(plane.rows() / 2, plane.cols() / 2);
    for (Eigen::Index y = 0; y < result.rows(); ++y)
        for (Eigen::Index x = 0; x < result.cols(); ++x)
            result(y, x) = plane.block<2, 2>(2 * y, 2 * x).mean();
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
    const float factor = noiseFactor(photo.sensor);
    return {factor * between(a.noise.scale, b.noise.scale), factor * between(a.noise.offset, b.noise.offset)};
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
