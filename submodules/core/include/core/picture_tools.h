#pragma once

#include <cstdint>
#include <color/geometry.h>
#include <model/image.h>

namespace core
{
/// Images with 8 bits per colour and three colours. Turns an image as the sensor saw it.
model::Image upright(model::Image image, color::Orientation orientation);
/// Cameras store small previews as 4:3, with black bars above and below a photo of 3:2. The image without them.
model::Image withoutBars(model::Image image);
/// With an area filter. An image is never enlarged.
model::Image reduced(model::Image image, int32_t longest_side);
/// Odd sides are rounded up.
model::Image halved(const model::Image & image);
/// Colours that sRGB does not have are clipped.
model::Image srgbFromAdobe(model::Image image);
}
