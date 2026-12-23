#pragma once

#include <optional>
#include "sensor_cells.h"

namespace analysis
{
/// See model::PhotoFacts::sharpness.
std::optional<float> measureSharpness(const SensorCells & cells);
}
