#pragma once

#include <cstddef>
#include <span>
#include <model/photo.h>

namespace render
{
/// The raw value at which the sensor clips. Files often tell a white level below it, and what is between them is as good as
/// the rest. Some cameras clip below the white level. The white level, when the photo does not show anything else.
float highestValue(const model::SensorInfo & sensor, std::span<const std::byte> samples);
}
