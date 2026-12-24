#pragma once

#include <cstddef>
#include <functional>
#include <vector>
#include <color/sensor.h>
#include <model/edit.h>
#include <model/image.h>
#include "gpu.h"

namespace render
{
using ReadSamples = std::function<std::vector<float>(const PixelRect & area)>;

/// The centre of the area near the spot that repairs it best. It compares the surroundings of the spot with those of every
/// place around it, in the samples of the sensor, so it does not depend on other edits.
model::Point findSource(const model::Spots & spots, size_t index, model::Size photo, const color::MosaicInfo & mosaic,
    const ReadSamples & read);
}
