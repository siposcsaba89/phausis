#include "highest_value.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace render
{
namespace
{
constexpr int32_t ROW_STEP = 8;
constexpr int64_t FEWEST_PIXELS = 8; /// fewer ones can be hot pixels
constexpr int64_t PIXELS_FOR_EACH_HOT_ONE = 1000000;
constexpr float SMALLEST_SHARE = 1e-4f; /// of all pixels
constexpr int64_t PEAK = 5; /// this many times more pixels than just below
}

float highestValue(const model::SensorInfo & sensor, std::span<const std::byte> samples)
{
    const color::LinearizationInfo & levels = sensor.linearization;
    if (sensor.mosaic.data_format != color::SampleType::UInt16 || !levels.linearization_table.empty())
        return levels.white_level;
    const uint16_t * values = reinterpret_cast<const uint16_t *>(samples.data());
    const color::Rect2i & area = levels.active_area;
    std::vector<int32_t> counts(65536);
    int64_t all = 0;
    for (int32_t y = 0; y < area.h; ++y)
    {
        if (y % ROW_STEP > 1)
            continue;
        const uint16_t * row = values + size_t(area.y + y) * sensor.size.width + area.x;
        for (int32_t x = 0; x < area.w; ++x)
            ++counts[row[x]];
        all += area.w;
    }
    int32_t highest = 65535;
    for (int64_t above = 0; highest > 0; --highest)
        if ((above += counts[highest]) >= std::max(FEWEST_PIXELS, all / PIXELS_FOR_EACH_HOT_ONE))
            break;
    const auto countFrom = [&](float share) { return std::accumulate(counts.begin() + int32_t(share * highest), counts.end(), int64_t(0)); };
    const int64_t peak = countFrom(0.998f);
    const bool is_clipped = float(peak) > SMALLEST_SHARE * float(all) && peak > PEAK * (countFrom(0.988f) - peak);
    const float black = levels.black_level + levels.black_delta_h + levels.black_delta_v;
    const bool is_plausible = float(highest) > std::lerp(black, levels.white_level, 0.7f);
    return float(highest) > levels.white_level || (is_clipped && is_plausible) ? float(highest) : levels.white_level;
}
}
