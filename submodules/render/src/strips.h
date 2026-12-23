#pragma once

#include <chrono>
#include <cstdint>
#include "gpu.h"

namespace render
{
/// Divides images into strips that take about 8 ms each, so that a visible preview can run in between. Nothing is more
/// important than a visible preview, so its strips are as large as the memory limit allows.
class StripPlanner
{
public:
    /// The next strip of an image that is finished up to first_row.
    Strip next(model::Size image, int32_t first_row, bool is_visible_preview) const;
    void measured(model::Size image, const Strip & strip, std::chrono::duration<double, std::milli> time);
private:
    int64_t m_pixels = int64_t(1) << 20;
};
}
