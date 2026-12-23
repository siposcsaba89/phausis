#pragma once

#include <optional>
#include <color/profile.h>
#include "sensor_cells.h"

namespace analysis
{
/// The camera colour of white, with a maximum of 1. Empty when the photo is too dark or too bright to tell.
/// The profile needs two colour matrices and two temperatures.
std::optional<Eigen::Vector3f> estimateNeutral(const SensorCells & cells, const color::CameraProfile & profile);
}
