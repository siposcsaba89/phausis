#include "strips.h"

#include <algorithm>
#include <bit>

namespace render
{
namespace
{
const double TARGET_MS = 8.0;
const int64_t MIN_PIXELS = int64_t(1) << 16;
const int64_t MAX_PIXELS = int64_t(1) << 21; /// limits the memory for the stages
const int32_t WORK_GROUP = 16;
}

Strip StripPlanner::next(model::Size image, int32_t first_row, bool is_visible_preview) const
{
    const int64_t pixels = is_visible_preview ? MAX_PIXELS : m_pixels;
    const int32_t rows = std::max(int32_t(pixels / image.width) / WORK_GROUP * WORK_GROUP, WORK_GROUP);
    return {first_row, std::min(rows, image.height - first_row)};
}

void StripPlanner::measured(model::Size image, const Strip & strip, std::chrono::duration<double, std::milli> time)
{
    const int64_t pixels = int64_t(image.width) * strip.rows;
    // the time of a small strip says little about a large one
    if (pixels < m_pixels / 2)
        return;
    const double possible = double(pixels) * TARGET_MS / std::max(time.count(), 0.001);
    // powers of two, so that small differences do not change the size of the images on the GPU
    m_pixels = int64_t(std::bit_floor(uint64_t(std::clamp(possible, double(MIN_PIXELS), double(MAX_PIXELS)))));
}
}
