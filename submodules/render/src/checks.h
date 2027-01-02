#pragma once

#include <model/error.h>
#include <model/photo.h>
#include <model/render.h>

namespace render
{
model::Result<void> checkRequest(const model::RenderRequest & request);
model::Result<void> checkSpots(const model::Spots & spots);
model::Result<void> checkLocalAdjustments(const model::LocalAdjustments & adjustments);
model::Result<void> checkProbe(model::Point point, float radius);
/// A photo that passes can be given to the kernels when its samples have the size sampleBytes().
model::Result<void> checkSensor(const model::SensorInfo & sensor);
size_t sampleBytes(const model::SensorInfo & sensor);
}
