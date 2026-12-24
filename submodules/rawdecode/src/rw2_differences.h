#pragma once

#include "rw2_blocks.h"

namespace rawdecode::rw2
{

/// These throw when the picture holds numbers that are too large. The edges of the sensor may hold anything.
/// The width must be a multiple of the samples in a block, and the data as large as the layout needs.

/// RawFormat 4: 12 bits, in turned sections.
const int DIFFERENCE_SAMPLES = 14;
void decodeDifferences(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic);

/// RawFormat 6: 14 samples of 12 bits or 11 of 14 bits in each block, without sections.
int wideDifferenceSamples(int bits);
void decodeWideDifferences(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic);

}
