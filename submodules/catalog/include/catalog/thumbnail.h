#pragma once

#include <cstdint>
#include <color/geometry.h>
#include <model/image.h>

namespace catalog
{
/// Images with 8 bits per colour and three colours. Turns an image as the sensor saw it.
model::Image upright(model::Image image, color::Orientation orientation);
/// With an area filter. An image is never enlarged.
model::Image reduced(model::Image image, int32_t longest_side);
/// Odd sides are rounded up.
model::Image halved(const model::Image & image);
}
