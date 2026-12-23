#include "logic/histogram.h"

#include <algorithm>
#include <cmath>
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

float binOf(size_t point)
{
    return float(point) * (BINS - 1) / (HistogramShape::POINTS - 1);
}

double pixelsOf(const model::RenderStatistics & statistics)
{
    const auto & counts = statistics.histogram[0];
    return std::accumulate(counts.begin(), counts.end(), 0.0);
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
            height = std::sqrt(smoothed(statistics.histogram[channel], binOf(i)));
            highest = std::max(highest, height);
        }
    if (highest > 0.0f)
        for (auto & heights : shape.heights)
            for (float & height : heights)
                height /= highest;
    return shape;
}

HistogramLine lineOf(const model::RenderStatistics & statistics)
{
    HistogramLine line{};
    const double pixels = pixelsOf(statistics);
    if (pixels > 0.0)
        for (size_t i = 0; i < line.size(); ++i)
        {
            float sum = 0.0f;
            for (const auto & counts : statistics.histogram)
                sum += smoothed(counts, binOf(i));
            line[i] = float(std::sqrt(sum / (statistics.histogram.size() * pixels)));
        }
    return line;
}

float blackShare(const model::RenderStatistics & statistics)
{
    uint32_t black = 0;
    for (const auto & counts : statistics.histogram)
        black = std::max(black, counts[0]);
    const double pixels = pixelsOf(statistics);
    return pixels > 0.0 ? float(black / pixels) : 0.0f;
}

std::string shareText(const Texts & texts, float share)
{
    const float percent = share * 100.0f;
    if (percent <= 0.0f)
        return texts.percent(0.0);
    if (percent < 0.1f)
        return "<" + texts.percent(0.1, 1);
    return texts.percent(percent, percent < 9.95f ? 1 : 0);
}
}
