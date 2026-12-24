#pragma once

#include <algorithm>
#include <span>

namespace color
{
/// Stays at the first and the last value outside of x, which must increase.
inline float interpolate(std::span<const float> x, std::span<const float> y, float v)
{
    const size_t i = std::ranges::upper_bound(x, v) - x.begin();
    if (i == 0)
        return y.front();
    if (i == x.size())
        return y.back();
    return y[i - 1] + (y[i] - y[i - 1]) * (v - x[i - 1]) / (x[i] - x[i - 1]);
}
}
