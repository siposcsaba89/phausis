#pragma once

#include <array>
#include <expected>
#include <optional>
#include <string>
#include <vector>
#include <Eigen/Dense>
#include "color/profile.h"

namespace color
{
/// White-balanced camera RGB to PCS (D50) from a white-balanced camera RGB to linear sRGB matrix.
Eigen::Matrix3f forwardMatrixFromSrgb(const Eigen::Matrix3f & camera_to_srgb);

/// XYZ to camera matrix that maps the white of the given temperature onto the given camera neutral.
Eigen::Matrix3f colorMatrixFromForward(const Eigen::Matrix3f & forward, float temperature,
    const Eigen::Vector3f & neutral);

/// Content of a profile written by tools/profile_fit.
struct CameraLookData
{
    struct ColourStage
    {
        std::array<float, 3> luma_weights;
        std::array<float, 4> chroma_matrix;
        std::array<float, CameraLook::SATURATION_KNOTS> saturation_luma;
        std::array<float, CameraLook::SATURATION_KNOTS> saturation_gain;
    };

    std::optional<std::string> picture_style;
    bool provisional = false;
    Eigen::Matrix3f camera_to_srgb;
    std::vector<float> curve_x;
    std::vector<float> curve_y;
    std::optional<ColourStage> colour_stage;
    std::optional<HueSatMap> hue_sat_map;
};

/// The white balance calibration is taken over from base. The error is a message.
std::expected<CameraProfile, std::string> makeCameraLookProfile(const CameraLookData & data, const CameraProfile & base);
}
