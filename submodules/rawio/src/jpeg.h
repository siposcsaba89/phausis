#pragma once

#include <cstdint>
#include <span>
#include <model/image_writer.h>

namespace rawio
{
/// With a preferred width the image is reduced to a half, a quarter or an eighth as long as it stays wider.
model::Image decodeJpeg(std::span<const uint8_t> jpeg, int32_t preferred_width = 0);
std::vector<std::byte> encodeJpeg(const model::Image & image, const model::JpegOptions & options);
}
