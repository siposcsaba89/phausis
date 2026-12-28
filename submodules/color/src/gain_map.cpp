#include "color/gain_map.h"

#include <algorithm>

namespace color
{
Eigen::Array3f GainMap::at(const Eigen::Vector2d & place) const
{
    const Eigen::Array2i last(grid.columns - 1, grid.rows - 1);
    const Eigen::Array2d position = ((place - grid.first).array() / grid.step.array()).max(0.0).min(last.cast<double>());
    const Eigen::Array2i low = position.cast<int>(), high = (low + 1).min(last);
    const Eigen::Array2f share = (position - low.cast<double>()).cast<float>();
    const auto point = [&](int x, int y) -> Eigen::Array3f {
        return Eigen::Map<const Eigen::Array3f>(gains[size_t(y) * size_t(grid.columns) + size_t(x)].data());
    };
    const Eigen::Array3f top = point(low.x(), low.y()) * (1.0f - share.x()) + point(high.x(), low.y()) * share.x();
    const Eigen::Array3f bottom = point(low.x(), high.y()) * (1.0f - share.x()) + point(high.x(), high.y()) * share.x();
    return top * (1.0f - share.y()) + bottom * share.y();
}
}
