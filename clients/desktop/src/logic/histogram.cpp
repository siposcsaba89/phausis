#include "logic/histogram.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numeric>

namespace desktop
{
namespace
{
constexpr int BINS = 256;
constexpr int REACH = 4;

/// Editing leaves gaps and spikes in single bins.
float smoothed(const std::array<uint32_t, BINS> & counts, float middle)
{
    float sum = 0.0f;
    float weights = 0.0f;
    const int from = std::max(1, int(std::ceil(middle - REACH)));
    const int to = std::min(BINS - 2, int(std::floor(middle + REACH)));
    for (int bin = from; bin <= to; ++bin)
    {
        const float weight = REACH + 0.5f - std::abs(float(bin) - middle);
        sum += weight * float(counts[size_t(bin)]);
        weights += weight;
    }
    return sum / weights;
}
}

HistogramShape shapeOf(const model::RenderStatistics & statistics)
{
    HistogramShape shape;
    float highest = 0.0f;
    for (size_t channel = 0; channel < shape.heights.size(); ++channel)
        for (size_t i = 0; i < HistogramShape::POINTS; ++i)
        {
            float & height = shape.heights[channel][i];
            height = std::sqrt(smoothed(statistics.histogram[channel],
                float(i) * (BINS - 1) / (HistogramShape::POINTS - 1)));
            highest = std::max(highest, height);
        }
    if (highest > 0.0f)
        for (auto & heights : shape.heights)
            for (float & height : heights)
                height /= highest;
    return shape;
}

float blackShare(const model::RenderStatistics & statistics)
{
    uint32_t black = 0;
    for (const auto & counts : statistics.histogram)
        black = std::max(black, counts[0]);
    const auto & counts = statistics.histogram[0];
    const double pixels = std::accumulate(counts.begin(), counts.end(), 0.0);
    return pixels > 0.0 ? float(black / pixels) : 0.0f;
}

std::string shareText(float share)
{
    const float percent = share * 100.0f;
    if (percent <= 0.0f)
        return "0%";
    if (percent < 0.1f)
        return "<0.1%";
    return percent < 9.95f ? std::format("{:.1f}%", percent) : std::format("{:.0f}%", percent);
}
}
