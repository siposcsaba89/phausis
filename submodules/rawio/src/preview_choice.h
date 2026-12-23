#pragma once

#include <cstdint>
#include <iterator>
#include <optional>
#include <span>

namespace rawio
{
/// The smallest width above the preferred one, otherwise the largest. The first one wins when two are equal.
inline std::optional<size_t> choosePreview(std::span<const int32_t> widths, int32_t preferred_width)
{
    std::optional<size_t> best, largest;
    for (size_t i = 0; i < widths.size(); ++i)
    {
        if (widths[i] > preferred_width && (!best || widths[i] < widths[*best]))
            best = i;
        if (!largest || widths[i] > widths[*largest])
            largest = i;
    }
    return best ? best : largest;
}
}
