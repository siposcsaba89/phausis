#pragma once

#include <cstdint>
#include <cstdio>
#include <model/photo.h>

namespace rawio
{
model::PhotoInfo jpegInfo(std::FILE & file);
/// As stored, not turned upright.
model::Image jpegPicture(std::FILE & file, int32_t preferred_width);
}
