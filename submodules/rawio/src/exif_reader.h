#pragma once

#include <cstdio>
#include <model/photo.h>

namespace rawio
{
/// Reads only the segments before the image. A JPEG without EXIF gives an empty result.
model::JpegInfo readJpegInfo(std::FILE & file);
}
