#pragma once

#include <model/image.h>
#include "gpu.h"

namespace render
{
/// Average colour of the pixels in a circle. At the border only the part inside the image counts. The pixel under the
/// point always counts.
Eigen::Vector3f averageColour(Gpu & gpu, const GpuPhoto & photo, model::Size size, model::Point point, float radius);
}
