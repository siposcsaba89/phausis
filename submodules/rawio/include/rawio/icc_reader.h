#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <Eigen/Dense>
#include <model/image.h>

namespace rawio
{
/// Red, green and blue with a curve each and a matrix, like the usual profiles of cameras, phones and screens.
struct RgbProfile
{
    std::array<std::array<float, 256>, 3> to_linear;
    Eigen::Matrix3f to_xyz; /// for D50
};

/// Nothing when it is damaged or of another kind.
std::optional<RgbProfile> parseRgbProfile(std::span<const uint8_t> icc);
RgbProfile adobeRgb();
/// Also with small differences, which nobody sees.
bool isSrgb(const RgbProfile & profile);
/// The image must have 8 bits per colour and three colours.
void convertToSrgb(model::Image & image, const RgbProfile & profile);
}
