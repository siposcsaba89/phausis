#include "color/srgb.h"

#include <algorithm>
#include <cmath>

namespace color
{
namespace
{
const Eigen::Vector3f D65_WHITE(0.95047f, 1.0f, 1.08883f);

float labCurve(float v)
{
    const float limit = 216.0f / 24389.0f;
    return v > limit ? std::cbrt(v) : (24389.0f / 27.0f * v + 16.0f) / 116.0f;
}
}

float srgbEncode(float linear)
{
    const float v = std::clamp(linear, 0.0f, 1.0f);
    return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

float srgbDecode(float encoded)
{
    const float v = std::clamp(encoded, 0.0f, 1.0f);
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

Eigen::Vector3f labFromLinearSrgb(const Eigen::Vector3f & rgb)
{
    Eigen::Matrix3f to_xyz;
    to_xyz << 0.4124564f, 0.3575761f, 0.1804375f,
              0.2126729f, 0.7151522f, 0.0721750f,
              0.0193339f, 0.1191920f, 0.9503041f;
    const Eigen::Vector3f f = (to_xyz * rgb).cwiseQuotient(D65_WHITE).unaryExpr(&labCurve);
    return {116.0f * f.y() - 16.0f, 500.0f * (f.x() - f.y()), 200.0f * (f.y() - f.z())};
}

float deltaE76(const Eigen::Vector3f & display_a, const Eigen::Vector3f & display_b)
{
    return (labFromLinearSrgb(display_a.unaryExpr(&srgbDecode)) -
        labFromLinearSrgb(display_b.unaryExpr(&srgbDecode))).norm();
}
}
