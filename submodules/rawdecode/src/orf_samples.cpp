#include "orf_samples.h"
#include "unpack.h"

#include <algorithm>
#include <cstdlib>

namespace rawdecode
{

namespace
{
const size_t STREAM_HEADER = 7;
const uint64_t MIN_BITS_PER_PIXEL = 6;
const size_t GROUP_PIXELS = 10, GROUP_BYTES = 16;
const uint64_t MOST_MISSING_BITS = 64;
const int MOST_ZEROS = 12;
const int MAX_12BIT = 4095;

struct Context
{
    int magnitude = 0;
    int trend = 0;
    int calm = 0;
};

int predict(const uint16_t * row, const uint16_t * up, int x)
{
    if (!up)
        return x >= 2 ? row[x - 2] : 0;
    if (x < 2)
        return up[x];
    const int west = row[x - 2], north = up[x], north_west = up[x - 2];
    const int dw = std::abs(west - north_west), dn = std::abs(north - north_west);
    const int between = std::max(dw, dn) > 32 ? west + north - north_west : (west + north) >> 1;
    const int nearest = dw > dn ? west : north;
    const bool is_between = std::min(west, north) < north_west && north_west < std::max(west, north);
    return is_between ? between : nearest;
}

void decompress(std::span<const uint8_t> data, int32_t width, int32_t height, uint16_t * mosaic)
{
    BitReader<BitOrder::HighFirst> in(data.subspan(STREAM_HEADER));
    const auto is_truncated = [&] { return in.missingBits() > MOST_MISSING_BITS; };
    for (int32_t y = 0; y < height; ++y)
    {
        Context contexts[2];
        uint16_t * row = mosaic + size_t(y) * size_t(width);
        const uint16_t * up = y >= 2 ? row - 2 * ptrdiff_t(width) : nullptr;
        for (int32_t x = 0; x < width; ++x)
        {
            Context & c = contexts[x & 1];
            const int extra = c.calm < 3 ? 2 : 0;
            const int n = std::max(2 + extra, int(std::bit_width(unsigned(c.magnitude))) - extra);
            if (n > 16)
                throw Error(Status::Corrupt, "invalid ORF bit stream");

            /// The sign, the two lowest bits of the value, zeros up to a one, and the magnitude. Never more than 31 bits.
            const uint32_t code = in.peek(32);
            const bool negative = code >> 31 != 0;
            const int low = int(code >> 29 & 3);
            int high = std::min(std::countl_zero(code << 3), MOST_ZEROS);
            int used = 3 + std::min(high + 1, MOST_ZEROS);
            if (high == MOST_ZEROS)
            {
                high = int(uint64_t(code << used) >> (16 + n) >> 1);
                used += 16 - n;
            }
            c.magnitude = high << n | int(code << used >> (32 - n));
            in.skip(used + n);
            const int diff = (negative ? ~c.magnitude : c.magnitude) + c.trend;
            c.trend = (diff * 3 + c.trend) >> 5;
            c.calm = c.magnitude > 16 ? 0 : c.calm + 1;

            const int value = predict(row, up, x) + (diff * 4 | low);
            if (value < 0 || value > MAX_12BIT)
                throw Error(Status::Corrupt, is_truncated() ? "truncated ORF bit stream" : "invalid ORF bit stream");
            row[x] = uint16_t(value);
        }
        if (is_truncated())
            throw Error(Status::Corrupt, "truncated ORF bit stream");
    }
}

/// The high bits come first, but the bytes of each word of 32 bits are turned round.
void unpackTurned(std::vector<uint8_t> & data, std::span<uint16_t> out)
{
    for (size_t i = 0; i + 4 <= data.size(); i += 4)
        std::reverse(data.begin() + ptrdiff_t(i), data.begin() + ptrdiff_t(i) + 4);
    unpackBits<BitOrder::HighFirst>(data, 12, out);
}

void unpackGroups(std::span<const uint8_t> data, std::span<uint16_t> out)
{
    for (size_t i = 0; i < out.size() / GROUP_PIXELS; ++i)
        unpackBits<BitOrder::LowFirst>(data.subspan(i * GROUP_BYTES, GROUP_BYTES), 12, out.subspan(i * GROUP_PIXELS, GROUP_PIXELS));
}
}

uint64_t OrfSamples::leastBytes() const
{
    const uint64_t pixels = uint64_t(width) * uint64_t(height);
    switch (packing)
    {
    case OrfPacking::Compressed: return std::max<uint64_t>(pixels * MIN_BITS_PER_PIXEL / 8, STREAM_HEADER + 1);
    case OrfPacking::Words: return pixels * 2;
    case OrfPacking::Packed: return pixels * 3 / 2;
    case OrfPacking::Halves: return odd_rows + pixels * 3 / 4;
    default: return pixels / GROUP_PIXELS * GROUP_BYTES;
    }
}

void OrfSamples::decode(Reader & reader, uint16_t * mosaic) const
{
    std::vector<uint8_t> data = reader.read(offset, size);
    const std::span<uint16_t> out(mosaic, size_t(width) * size_t(height));
    switch (packing)
    {
    case OrfPacking::Compressed: return decompress(data, width, height, mosaic);
    case OrfPacking::Packed: return unpackTurned(data, out);
    case OrfPacking::Groups: return unpackGroups(data, out);
    case OrfPacking::Words:
        unpackWords(data.data(), order, out);
        for (uint16_t & sample : out)
            sample >>= 16 - bits;
        return;
    case OrfPacking::Halves:
        for (size_t y = 0; y < size_t(height); ++y)
        {
            const size_t row_bytes = size_t(width) * 3 / 2;
            const size_t start = y / 2 * row_bytes + (y % 2 ? size_t(odd_rows) : 0);
            unpackBits<BitOrder::HighFirst>(std::span(data).subspan(start, row_bytes), 12, out.subspan(y * size_t(width), size_t(width)));
        }
    }
}

}
