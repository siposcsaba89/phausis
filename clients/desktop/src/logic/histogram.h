#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <model/render.h>
#include "logic/texts.h"

namespace desktop
{
/// The outlines of the histogram, 0 to 1 of the highest point. All channels have the same scale.
struct HistogramShape
{
    static constexpr size_t POINTS = 128;

    std::array<std::array<float, POINTS>, 3> heights{}; /// red, green, blue

    bool operator==(const HistogramShape &) const = default;
};

/// Clipped pixels are left out, because their peak would flatten everything else.
HistogramShape shapeOf(const model::RenderStatistics & statistics);

/// All channels together as one line. The heights of two pictures can be compared, whatever their sizes are.
using HistogramLine = std::array<float, HistogramShape::POINTS>;

HistogramLine lineOf(const model::RenderStatistics & statistics);

/// The largest share of a channel that is black.
float blackShare(const model::RenderStatistics & statistics);
std::string shareText(const Texts & texts, float share);
}
