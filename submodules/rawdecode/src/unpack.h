#pragma once

#include "bits.h"
#include "reader.h"

namespace rawdecode
{

/// Samples of up to 16 bits without gaps between them.
template <BitOrder ORDER>
void unpackBits(std::span<const uint8_t> data, int bits, std::span<uint16_t> out)
{
    BitReader<ORDER> in(data);
    for (uint16_t & sample : out)
        sample = uint16_t(in.take(bits));
}

/// Samples in words of 16 bits. The data must hold them all.
inline void unpackWords(const uint8_t * data, ByteOrder order, std::span<uint16_t> out)
{
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = u16(data + i * 2, order);
}

}
