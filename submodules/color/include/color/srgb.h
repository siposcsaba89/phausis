#pragma once

#include <Eigen/Dense>

namespace color
{
/// Values outside 0 to 1 are clipped.
float srgbEncode(float linear);
float srgbDecode(float encoded);

Eigen::Vector3f labFromLinearSrgb(const Eigen::Vector3f & rgb);

/// CIE 1976 difference of two sRGB display values.
float deltaE76(const Eigen::Vector3f & display_a, const Eigen::Vector3f & display_b);
}
