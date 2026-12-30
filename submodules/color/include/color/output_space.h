#pragma once

#include <string_view>
#include <utility>
#include <Eigen/Dense>

namespace color
{
/// The colours of an exported file.
enum class OutputSpace
{
    Srgb,
    DisplayP3,
    AdobeRgb,
    ProPhoto
};

/// For settings and commands.
constexpr std::pair<OutputSpace, std::string_view> OUTPUT_SPACE_NAMES[] = {{OutputSpace::Srgb, "srgb"}, {OutputSpace::DisplayP3, "display-p3"},
    {OutputSpace::AdobeRgb, "adobe-rgb"}, {OutputSpace::ProPhoto, "prophoto"}};

/// From linear values to XYZ, adapted to D50 with the Bradford method as ICC profiles need it.
Eigen::Matrix3d toXyzD50(OutputSpace space);
/// From XYZ under D65 to XYZ under D50.
Eigen::Matrix3d adaptationToD50();
Eigen::Matrix3d fromLinearSrgb(OutputSpace space);
/// The curve from stored to linear values is this power. 0 for the curve of sRGB.
double powerOf(OutputSpace space);
}
