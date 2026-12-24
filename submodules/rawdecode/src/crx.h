#pragma once

#include <cstdint>
#include <span>

namespace rawdecode
{

/// Of a raw image in a CR3 file.
struct CrxHeader
{
    uint32_t version = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t tile_width = 0;
    int32_t tile_height = 0;
    int32_t bits = 0;
    int32_t median_bits = 0;
    int32_t cfa_layout = 0; /// 0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR
    int32_t encoding = 0;
    int32_t levels = 0; /// of the wavelet, 0 when lossless
    uint32_t header_size = 0; /// at the start of the data
};

/// Throws Error. Takes the content of the box CMP1.
CrxHeader readCrxHeader(std::span<const uint8_t> box);
/// Throws Error. Writes width * height values and uses several threads.
void decodeCrx(const CrxHeader & header, std::span<const uint8_t> data, uint16_t * mosaic);

}
