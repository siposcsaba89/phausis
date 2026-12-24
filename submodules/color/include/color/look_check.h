#pragma once

#include <expected>
#include <string>
#include <Eigen/Dense>
#include "color/camera_look.h"

namespace color
{
/// Display value the look gives a white-balanced camera colour. Leaves HueSatMap out.
Eigen::Vector3f displayColour(const CameraLookData & look, const Eigen::Vector3f & camera);

/// Refuses looks that no camera has, such as those of a failed fit or a damaged file. The error is a message.
std::expected<void, std::string> checkLook(const CameraLookData & look);
}
