#pragma once

#include <cstddef>
#include <span>
#include <model/photo.h>

namespace render
{
/// Measures the colour fringes of the lens in the photo, unless the file tells them or they are measured already. The renderer
/// does it for every photo it reads. Whoever reads a photo earlier can do it then.
void measureLens(model::PhotoInfo & info, std::span<const std::byte> samples);
}
