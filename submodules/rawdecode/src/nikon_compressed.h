#pragma once

#include <cstdint>
#include <span>
#include <vector>
#include "reader.h"

namespace rawdecode
{

/// The tag of a compressed NEF that says how to decode it.
struct NikonTable
{
    std::vector<uint8_t> data;
    ByteOrder order = ByteOrder::Little;
};

/// Throws Error. Lossless and lossy compressed NEF with 12 or 14 bits.
void decodeNikon(std::span<const uint8_t> data, const NikonTable & table, int bits, int32_t width, int32_t height,
    uint16_t * mosaic);

}
