#pragma once

#include <cstddef>
#include <vector>
#include <Eigen/Dense>
#include "color/types.h"

namespace color
{
struct ToneCurve
{
    std::vector<Eigen::Vector2f> points; /// empty: the curve of the profile

    bool operator==(const ToneCurve &) const = default;
};

const float * getDefaultToneTableData();
size_t getDefaultToneTableSize();

enum LUTCurveType
{
    LUT_CURVE_TYPE_SPLINE = 0,
    LUT_CURVE_TYPE_LINEAR = 1
};

void calculateLookUpTable(
    const std::vector<Eigen::Vector2f> & control_points,
    TableF & lut,
    LUTCurveType lut_type = LUT_CURVE_TYPE_SPLINE,
    int width = 1025,
    int height = 1);
}
