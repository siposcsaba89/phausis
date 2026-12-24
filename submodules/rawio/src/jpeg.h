#pragma once

#include <cstdint>
#include <span>
#include <vector>
#include <model/image_writer.h>

namespace rawio
{
/// With a preferred width the image is reduced to a half, a quarter or an eighth as long as it stays wider. The colours are
/// those of the file. Its colour profile, if it has one, goes to the given place.
model::Image decodeJpeg(std::span<const uint8_t> jpeg, int32_t preferred_width = 0, std::vector<uint8_t> * profile = nullptr);
std::vector<std::byte> encodeJpeg(const model::Image & image, const model::JpegOptions & options);
}
