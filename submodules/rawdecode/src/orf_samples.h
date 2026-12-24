#pragma once

#include "formats.h"

namespace rawdecode
{

enum class OrfPacking
{
    Compressed,
    Words, /// of 16 bits, with the sample in the upper ones
    Packed, /// 12 bits, in words of 32 bits
    Halves, /// 12 bits, first the even rows, then the odd ones
    Groups /// 10 samples of 12 bits and an empty byte
};

class OrfSamples : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    int bits = 12; /// only for words
    ByteOrder order = ByteOrder::Little;
    OrfPacking packing = OrfPacking::Compressed;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint64_t odd_rows = 0; /// where they start in the data, only for halves

    /// The least that the data of such an image take.
    uint64_t leastBytes() const;
    void decode(Reader & reader, uint16_t * mosaic) const override;
};

}
