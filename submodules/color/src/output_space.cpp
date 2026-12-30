#include <color/output_space.h>

namespace color
{
namespace
{
using Eigen::Matrix3d;
using Eigen::Vector3d;

const Vector3d D50(0.9642, 1.0, 0.8249);

struct Definition
{
    double red_x, red_y, green_x, green_y, blue_x, blue_y;
    bool is_d50;
    double power;
};

Definition definition(OutputSpace space)
{
    switch (space)
    {
    case OutputSpace::DisplayP3: return {0.680, 0.320, 0.265, 0.690, 0.150, 0.060, false, 0.0};
    case OutputSpace::AdobeRgb: return {0.64, 0.33, 0.21, 0.71, 0.15, 0.06, false, 563.0 / 256.0};
    case OutputSpace::ProPhoto: return {0.7347, 0.2653, 0.1596, 0.8404, 0.0366, 0.0001, true, 461.0 / 256.0};
    case OutputSpace::Srgb: break;
    }
    return {0.64, 0.33, 0.30, 0.60, 0.15, 0.06, false, 0.0};
}

Vector3d toXyz(double x, double y)
{
    return {x / y, 1.0, (1.0 - x - y) / y};
}
}

Matrix3d adaptationToD50()
{
    const Matrix3d bradford{{0.8951, 0.2664, -0.1614}, {-0.7502, 1.7135, 0.0367}, {0.0389, -0.0685, 1.0296}};
    const Vector3d scale = (bradford * D50).cwiseQuotient(bradford * toXyz(0.3127, 0.3290));
    return bradford.inverse() * scale.asDiagonal() * bradford;
}

Matrix3d toXyzD50(OutputSpace space)
{
    const Definition values = definition(space);
    Matrix3d primaries;
    primaries << toXyz(values.red_x, values.red_y), toXyz(values.green_x, values.green_y), toXyz(values.blue_x, values.blue_y);
    if (!values.is_d50)
        primaries = (adaptationToD50() * primaries).eval();
    const Vector3d light = primaries.inverse() * D50;
    return primaries * light.asDiagonal();
}

Matrix3d fromLinearSrgb(OutputSpace space)
{
    return toXyzD50(space).inverse() * toXyzD50(OutputSpace::Srgb);
}

double powerOf(OutputSpace space)
{
    return definition(space).power;
}
}
