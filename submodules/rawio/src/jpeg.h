#pragma once

#include <cstdint>
#include <span>
#include <model/image_writer.h>

namespace rawio
{
model::Image decodeJpeg(std::span<const uint8_t> jpeg);
std::vector<std::byte> encodeJpeg(const model::Image & image, const model::JpegOptions & options);
}
