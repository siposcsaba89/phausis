#include "rw2_packed.h"

namespace rawdecode::rw2
{

int packedSamples(int bits)
{
    return bits == 12 ? 10 : 9;
}

void decodePacked(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic)
{
    const int samples = packedSamples(layout.bits), bits = layout.bits;
    const uint64_t mask = (uint64_t(1) << bits) - 1;
    decodeRows(layout, samples, mosaic, [&](uint64_t number, uint16_t * out) {
        Block block = blockInSections(data, number);
        for (int i = 0; i < samples; ++i)
        {
            out[i] = uint16_t(block.low & mask);
            block.low = block.low >> bits | block.high << (64 - bits);
            block.high >>= bits;
        }
    }, [](int32_t, const uint16_t *) {});
}

}
