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

/// The black of a sample is the black level and the sum of these three at its place.
struct BlackOffsets
{
    int32_t pattern_columns = 1;
    int32_t pattern_rows = 1;
    std::vector<float> pattern{0.0f}; /// row by row, repeats from the corner of the active area
    std::vector<float> columns; /// of the active area, or empty
    std::vector<float> rows;
};

struct LinearizationInfo
{
    float black_level = 0.0f; /// the mean of all samples, see setBlack()
    float white_level = 0.0f;
    BlackOffsets black_offsets;
    Rect2i active_area;
    std::vector<uint16_t> linearization_table;
};
}
