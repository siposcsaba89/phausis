#pragma once

#include "color/sensor.h"

namespace color
{
inline constexpr int32_t XTRANS_SIDE = 6;

inline bool isBayer(const MosaicInfo & mosaic)
{
    return mosaic.pattern >= MosaicInfo::PATTERN_RGGB && mosaic.pattern <= MosaicInfo::PATTERN_BGGR;
}

/// The smallest square with all three colours at every place of the sensor: 2 for Bayer, 3 for X-Trans.
inline int32_t cellSide(const MosaicInfo & mosaic)
{
    return mosaic.pattern == MosaicInfo::PATTERN_XTRANS ? XTRANS_SIDE / 2 : 2;
}

/// 0 red, 1 green, 2 blue. The place counts from the corner of the active area and must not be negative.
inline int32_t colourAt(const MosaicInfo & mosaic, int32_t x, int32_t y)
{
    if (mosaic.pattern == MosaicInfo::PATTERN_XTRANS)
        return mosaic.xtrans[size_t(y % XTRANS_SIDE * XTRANS_SIDE + x % XTRANS_SIDE)];
    return ((y + mosaic.pattern / 2) & 1) + ((x + (mosaic.pattern & 1)) & 1);
}

/// The mosaic of a part that starts at this place, which can be outside of the photo.
inline MosaicInfo startingAt(const MosaicInfo & mosaic, int32_t x, int32_t y)
{
    MosaicInfo result = mosaic;
    if (mosaic.pattern != MosaicInfo::PATTERN_XTRANS)
    {
        result.pattern = MosaicInfo::Pattern(mosaic.pattern ^ ((x & 1) | (y & 1) << 1));
        return result;
    }
    const auto inside = [](int32_t place) { return (place % XTRANS_SIDE + XTRANS_SIDE) % XTRANS_SIDE; };
    for (int32_t row = 0; row < XTRANS_SIDE; ++row)
        for (int32_t column = 0; column < XTRANS_SIDE; ++column)
            result.xtrans[size_t(row * XTRANS_SIDE + column)] = uint8_t(colourAt(mosaic, inside(x) + column, inside(y) + row));
    return result;
}
}
