#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "color/types.h"

namespace color
{
struct MosaicInfo
{
    enum Pattern : int32_t
    {
        PATTERN_RGGB = 0,
        PATTERN_BGGR = 3,
        PATTERN_GBRG = 2,
        PATTERN_GRBG = 1,
        PATTERN_XTRANS = 4,
        PATTERN_LINEAR = 5, /// no mosaic, every pixel has red, green and blue
        PATTERN_NON_SET = 256
    };

    Pattern pattern = PATTERN_NON_SET;
    SampleType data_format = SampleType::UInt8;

    /// Only for X-Trans: 6 x 6 colours, row by row, from the corner of the active area. 0 red, 1 green, 2 blue.
    std::array<uint8_t, 36> xtrans{};
};

struct LinearizationInfo
{
    float black_level = 0.0f;
    float white_level = 0.0f;
    float black_delta_h = 0.0f;
    float black_delta_v = 0.0f;
    Rect2i active_area;
    std::vector<uint16_t> linearization_table;
};
}
