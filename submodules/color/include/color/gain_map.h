#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <Eigen/Dense>

namespace color
{
/// Points at even steps over the active area of the sensor, which is 0 to 1 in both directions. Outside of them the nearest one counts.
struct PointGrid
{
    int32_t columns = 1;
    int32_t rows = 1;
    Eigen::Vector2d first{0.0, 0.0};
    Eigen::Vector2d step{1.0, 1.0};

    bool operator==(const PointGrid &) const = default;
};

/// By how much red, green and blue of the sensor are brightened at each place.
struct GainMap
{
    PointGrid grid;
    std::vector<std::array<float, 3>> gains; /// row by row

    Eigen::Array3f at(const Eigen::Vector2d & place) const;

    bool operator==(const GainMap &) const = default;
};

/// By how much a colour is brightened, which depends on its place and its brightness. For linear ProPhoto before the exposure.
struct GainTable
{
    PointGrid grid;
    int32_t levels = 1;
    std::array<float, 5> weights{}; /// of red, green, blue, the smallest and the largest of them, for the brightness from 0 to 1
    float gamma = 1.0f;
    std::vector<float> gains; /// level by level for each point, row by row

    bool operator==(const GainTable &) const = default;
};
}
