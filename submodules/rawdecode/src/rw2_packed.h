#pragma once

#include "rw2_blocks.h"

namespace rawdecode::rw2
{

/// RawFormat 5: 10 samples of 12 bits or 9 of 14 bits in each block. The layout has one of these numbers of bits.
int packedSamples(int bits);
/// The width must be a multiple of packedSamples(), the data have sectionsSize().
void decodePacked(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic);

}
