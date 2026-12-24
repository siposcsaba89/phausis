#pragma once

#include <model/photo.h>
#include "failure.h"

namespace rawio
{
/// These need a running DngSdk.
model::PhotoInfo dngInfo(FilePtr file);
std::vector<std::byte> dngSamples(FilePtr file);
model::Image dngPreview(FilePtr file, int32_t preferred_width);
model::StoredThumbnail dngThumbnail(FilePtr file, int32_t preferred_width);
}
