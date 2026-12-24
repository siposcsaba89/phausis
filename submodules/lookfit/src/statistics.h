#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace lookfit
{
/// Between two values it interpolates, like numpy. The list must not be empty.
template <typename T>
T percentile(std::vector<T> values, double percent)
{
    const double place = percent / 100.0 * double(values.size() - 1);
    const size_t low = size_t(place);
    std::ranges::nth_element(values, values.begin() + low);
    const T value = values[low];
    if (low + 1 == values.size())
        return value;
    const T next = *std::min_element(values.begin() + low + 1, values.end());
    return T(value + (next - value) * (place - double(low)));
}

template <typename T>
T median(std::vector<T> values)
{
    return percentile(std::move(values), 50.0);
}
}
