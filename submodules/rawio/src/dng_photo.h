#pragma once

#include <model/file_reader.h>
#include <model/photo.h>

namespace rawio
{
/// These need a running DngSdk.
model::PhotoInfo dngInfo(const model::FileReader & file);
std::vector<std::byte> dngSamples(const model::FileReader & file);
model::Image dngPreview(const model::FileReader & file, int32_t preferred_width);
model::StoredThumbnail dngThumbnail(const model::FileReader & file, int32_t preferred_width);
}
