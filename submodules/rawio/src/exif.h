#pragma once

#include <cstddef>
#include <vector>
#include <model/image.h>
#include <model/metadata.h>

namespace rawio
{
/// The JPEG must come from the encoder, which starts it with a JFIF segment.
void insertExif(std::vector<std::byte> & jpeg, const model::Metadata & metadata, model::Size size, bool is_srgb);
}
