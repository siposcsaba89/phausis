#pragma once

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
        PATTERN_NON_SET = 256
    };

    Pattern pattern = PATTERN_NON_SET;
    SampleType data_format = SampleType::UInt8;

    TableU8 color_table; //0 red 1 green 2 blue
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
