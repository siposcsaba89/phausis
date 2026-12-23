#include "probe_area.h"

#include <algorithm>
#include <cmath>

namespace render
{
namespace
{
const int32_t MAX_PIXELS_AT_ONCE = 1 << 20;
}

Eigen::Vector3f averageColour(Gpu & gpu, const GpuPhoto & photo, model::Size size, model::Point point, float radius)
{
    const int32_t x = std::min(int32_t(point.x * float(size.width)), size.width - 1);
    const int32_t y = std::min(int32_t(point.y * float(size.height)), size.height - 1);
    const double reach = double(radius) * size.width;
    const int32_t steps = int32_t(reach);
    const int32_t left = std::max(x - steps, 0), right = std::min(x + steps, size.width - 1);
    const int32_t top = std::max(y - steps, 0), bottom = std::min(y + steps, size.height - 1);
    const int32_t width = right - left + 1;
    const int32_t rows_at_once = std::max(MAX_PIXELS_AT_ONCE / width, 1);

    Eigen::Vector3d sum = Eigen::Vector3d::Zero();
    int64_t count = 0;
    for (int32_t first = top; first <= bottom; first += rows_at_once)
    {
        const PixelRect area{left, first, width, std::min(rows_at_once, bottom - first + 1)};
        const std::vector<Eigen::Vector3f> pixels = gpu.read(photo, area);
        for (int32_t row = 0; row < area.height; ++row)
        {
            const double dy = area.y + row - y;
            const int32_t half = int32_t(std::sqrt(std::max(reach * reach - dy * dy, 0.0)));
            for (int32_t column = std::max(x - half, left); column <= std::min(x + half, right); ++column)
            {
                sum += pixels[size_t(row) * width + (column - left)].cast<double>();
                ++count;
            }
        }
    }
    return (sum / double(count)).cast<float>();
}
}
