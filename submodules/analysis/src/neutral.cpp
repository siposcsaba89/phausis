#include "neutral.h"

#include <algorithm>
#include <cmath>
#include <color/color_temperature.h>
#include <color/conversion.h>

namespace analysis
{
namespace
{
const size_t MIN_BLOCKS = 50;
const float MIN_LEVEL = 0.003f;

const float BIN_WIDTH = 0.02f;
const int BINS = 200;
const float FIRST_BIN = -3.0f;

/// Chosen with 200 photos and checked with 200 others, against the white balance of the camera.
const float COLOUR_TOLERANCE = 0.08f;
const float VOTE_FLOOR = 0.003f;
const float USUAL_MIRED = 203.0f;
const float MIRED_SPREAD = 40.0f;
const float UNUSUAL_LIGHT = 0.03f;
const float TINT_SPREAD = 18.0f;

using Chroma = Eigen::Vector2f; /// logarithms of red / green and blue / green

struct Vote
{
    Chroma chroma;
    float weight;
};

Chroma toChroma(const Eigen::Vector3f & colour)
{
    return {std::log(colour.x() / colour.y()), std::log(colour.z() / colour.y())};
}

/// Bright blocks count more, because they show the colour of the light more often.
std::vector<Vote> collectVotes(const std::vector<SensorCells::Block> & blocks)
{
    std::vector<const SensorCells::Block *> usable;
    std::vector<float> levels;
    for (const SensorCells::Block & block : blocks)
        if (!block.is_clipped && block.mean.minCoeff() > MIN_LEVEL)
        {
            usable.push_back(&block);
            levels.push_back(block.mean.maxCoeff());
        }
    if (usable.size() < MIN_BLOCKS)
        return {};
    const auto bright = levels.begin() + ptrdiff_t(levels.size() * 99 / 100);
    std::ranges::nth_element(levels, bright);

    std::vector<float> histogram(size_t(BINS) * BINS);
    float total = 0.0f;
    for (const SensorCells::Block * block : usable)
    {
        const Eigen::Array2f bin = ((toChroma(block->mean).array() - FIRST_BIN) / BIN_WIDTH).floor();
        const float weight = std::min(block->mean.maxCoeff() / *bright, 1.0f);
        total += weight;
        if (bin.minCoeff() >= 0.0f && bin.maxCoeff() < float(BINS))
            histogram[size_t(bin.y()) * BINS + size_t(bin.x())] += weight;
    }
    std::vector<Vote> votes;
    for (int y = 0; y < BINS; ++y)
        for (int x = 0; x < BINS; ++x)
            if (const float weight = histogram[size_t(y) * BINS + x]; weight > 0.0f)
                votes.push_back({(Eigen::Array2f(float(x), float(y)) + 0.5f) * BIN_WIDTH + FIRST_BIN, weight / total});
    return votes;
}

Eigen::Vector3f cameraWhite(const color::CameraProfile & profile, float temperature, float tint)
{
    const float share = color::findLinearInterpolationCoefficient(profile.calibration_temperatures[0],
        profile.calibration_temperatures[1], temperature);
    const Eigen::Matrix3f matrix = share * profile.T_ColorMatrices[0] + (1.0f - share) * profile.T_ColorMatrices[1];
    return matrix * color::xy2XYZ(color::ColorTemperature(temperature, tint).xyWite());
}
}

std::optional<Eigen::Vector3f> estimateNeutral(const SensorCells & cells, const color::CameraProfile & profile)
{
    const std::vector<Vote> votes = collectVotes(cells.blocks);
    if (votes.empty())
        return std::nullopt;

    /// Each possible light is as likely as the number of blocks that would be grey in it, times how usual the light is.
    Chroma sum = Chroma::Zero();
    float total = 0.0f;
    for (float mired = 100.0f; mired <= 430.0f; mired += 6.0f)
        for (float tint = -40.0f; tint <= 40.0f; tint += 5.0f)
        {
            const Eigen::Vector3f white = cameraWhite(profile, 1e6f / mired, tint);
            if (!(white.minCoeff() > 0.0f))
                continue;
            const Chroma chroma = toChroma(white);
            float grey = VOTE_FLOOR;
            for (const Vote & vote : votes)
                grey += vote.weight * std::exp((vote.chroma - chroma).squaredNorm() / (-2.0f * COLOUR_TOLERANCE * COLOUR_TOLERANCE));
            const float mired_distance = (mired - USUAL_MIRED) / MIRED_SPREAD, tint_distance = tint / TINT_SPREAD;
            const float likelihood = grey * (std::exp(-0.5f * mired_distance * mired_distance) + UNUSUAL_LIGHT) *
                std::exp(-0.5f * tint_distance * tint_distance);
            sum += likelihood * chroma;
            total += likelihood;
        }
    if (!(total > 0.0f) || !sum.allFinite())
        return std::nullopt;
    const Chroma mean = sum / total;
    const Eigen::Vector3f neutral(std::exp(mean.x()), 1.0f, std::exp(mean.y()));
    return neutral / neutral.maxCoeff();
}
}
