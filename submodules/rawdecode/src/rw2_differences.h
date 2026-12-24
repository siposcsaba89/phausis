#pragma once

#include "reader.h"

#include <span>

namespace rawdecode::rw2
{

/// The samples of RawFormat 4: 12 bits, as differences in blocks of 14 samples. The width must be a multiple of 14.
uint64_t differencesSize(int32_t width, int32_t height);
/// The data must have the size above. Only the samples in the picture are checked, because the edges of the sensor hold anything.
void decodeDifferences(std::span<const uint8_t> data, int32_t width, int32_t height, const Rect & picture, uint16_t * mosaic);

}
