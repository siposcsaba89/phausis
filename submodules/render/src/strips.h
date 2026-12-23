#pragma once

#include <chrono>
#include <cstdint>
#include "gpu.h"

namespace render
{
/// Divides images into strips that take about 8 ms each, so that a preview can run in between.
class StripPlanner
{
public:
    /// The next strip of an image that is finished up to first_row.
    Strip next(model::Size image, int32_t first_row) const;
    void measured(model::Size image, const Strip & strip, std::chrono::duration<double, std::milli> time);
private:
    int64_t m_pixels = int64_t(1) << 20;
};
}
