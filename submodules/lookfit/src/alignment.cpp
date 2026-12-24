#include "alignment.h"

namespace lookfit
{
Eigen::Matrix<double, 2, 8> Alignment::basis(model::Size size, const Eigen::Vector2d & at)
{
    const double half = size.width / 2.0;
    const double u = (at.x() - half) / half, v = (at.y() - size.height / 2.0) / half;
    const double r2 = u * u + v * v;
    Eigen::Matrix<double, 2, 8> rows;
    rows << 1.0, u, v, 0.0, 0.0, 0.0, u * r2, u * r2 * r2,
            0.0, 0.0, 0.0, 1.0, u, v, v * r2, v * r2 * r2;
    return rows;
}

Eigen::Vector2d Alignment::operator()(const Eigen::Vector2d & at) const
{
    const double half = size.width / 2.0, middle_y = size.height / 2.0;
    const double x = at.x() - half, y = at.y() - middle_y;
    const double u = x / half, v = y / half, r2 = u * u + v * v;
    const Correction & c = correction;
    const double radial = r2 * (c[6] + c[7] * r2);
    return {(x - shift.x()) / scale + half + c[0] + c[1] * u + c[2] * v + u * radial,
            (y - shift.y()) / scale + middle_y + c[3] + c[4] * u + c[5] * v + v * radial};
}
}
