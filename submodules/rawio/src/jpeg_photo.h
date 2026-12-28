#pragma once

#include <cstdint>
#include <model/file_reader.h>
#include <model/photo.h>

namespace rawio
{
model::PhotoInfo jpegInfo(const model::FileReader & file);
/// As stored, not turned upright.
model::Image jpegPicture(const model::FileReader & file, int32_t preferred_width);
}
