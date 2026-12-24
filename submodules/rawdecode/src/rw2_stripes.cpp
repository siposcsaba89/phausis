#include "rw2_stripes.h"
#include "bits.h"

#include <algorithm>

namespace rawdecode::rw2
{

namespace
{
const size_t MOST_STRIPES = 12;
const size_t MOST_THREADS = 12;
const int MOST_CODE_BITS = 16;
const size_t MOST_CODES = 17;

/// Lists begin with their count and are longer than it needs.
template <typename Number>
std::vector<uint32_t> readList(const Ifd & tags, uint16_t tag, size_t numbers_of_an_entry = 1)
{
    const std::vector<uint8_t> data = tags.bytes(tag, 2);
    const size_t count = u16(data.data()) * numbers_of_an_entry;
    if (count == 0 || count * sizeof(Number) > data.size() - 2)
        throw Error(Status::Corrupt, "invalid list in a Panasonic file");
    std::vector<uint32_t> list(count);
    for (size_t i = 0; i < count; ++i)
        list[i] = sizeof(Number) == 2 ? u16(&data[2 + i * 2]) : u32(&data[2 + i * 4]);
    return list;
}

void refuseUnknownModes(const Ifd & tags)
{
    const auto isOnly = [](const std::vector<uint32_t> & list, uint32_t value) { return std::ranges::count(list, value) == std::ssize(list); };
    const uint32_t no_slope = 1 << 16;
    if (!isOnly(readList<uint32_t>(tags, 0x0039), no_slope) || !isOnly(readList<uint32_t>(tags, 0x003A), 0))
        throw Error(Status::Unsupported, "Panasonic files with a curve (RawFormat 8) are not supported");
    if (!isOnly(readList<uint16_t>(tags, 0x0041), 0))
        throw Error(Status::Unsupported, "Panasonic files with lossy compression (RawFormat 8) are not supported");
    if (tags.value(0x0043) != 1)
        throw Error(Status::Unsupported, "this high resolution mode of Panasonic (RawFormat 8) is not supported");
    if (tags.value(0x003D) != tags.value(0x003E))
        throw Error(Status::Unsupported, "this start of the samples in a Panasonic file (RawFormat 8) is not supported");
}

/// Some codes are the beginning of later ones. The first that fits counts.
DifferenceCodes readCodes(const Ifd & tags)
{
    const std::vector<uint32_t> list = readList<uint16_t>(tags, 0x0040, 2);
    const size_t count = list.size() / 2;
    DifferenceCodes codes;
    for (size_t i = 0; i < count; ++i)
        codes.most_bits = std::max(codes.most_bits, int(list[i * 2]));
    if (count > MOST_CODES || codes.most_bits > MOST_CODE_BITS)
        throw Error(Status::Corrupt, "invalid codes in a Panasonic file");
    codes.entries.resize(size_t(1) << codes.most_bits);
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t length = list[i * 2], code = list[i * 2 + 1];
        if (length == 0 || code >> length != 0)
            throw Error(Status::Corrupt, "invalid codes in a Panasonic file");
        const size_t size = codes.entries.size() >> length;
        for (DifferenceCodes::Entry & entry : std::span(codes.entries).subspan(code * size, size))
            if (entry.length == 0)
                entry = {uint8_t(length), uint8_t(i)};
    }
    return codes;
}

uint64_t leastBitsOfSample(const DifferenceCodes & codes)
{
    int least = 2 * MOST_CODE_BITS;
    for (const DifferenceCodes::Entry & entry : codes.entries)
        if (entry.length)
            least = std::min(least, entry.length + entry.bits);
    return uint64_t(least);
}

/// Loops are easier when the first bit of the stream is the highest one of a byte.
void turnBits(std::span<uint8_t> data)
{
    for (uint8_t & byte : data)
    {
        const unsigned nibbles = byte >> 4 | byte << 4;
        const unsigned pairs = (nibbles >> 2 & 0x33) | (nibbles & 0x33) << 2;
        byte = uint8_t((pairs >> 1 & 0x55) | (pairs & 0x55) << 1);
    }
}

/// Cells of 2 x 2 samples, of which each is a difference to the same place of the cell on the left.
void decodeStripe(const Stripes & stripes, const Stripe & stripe, const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic)
{
    BitReader<BitOrder::HighFirst> in(data);
    const DifferenceCodes::Entry * entries = stripes.codes.entries.data();
    const int unused_bits = 32 - stripes.codes.most_bits;
    const int32_t highest = stripes.highest;
    std::array<int32_t, 4> start = stripes.start;
    bool has_unknown_code = false;
    const auto add = [&](int32_t & value) {
        const uint32_t next = in.peek(32);
        const DifferenceCodes::Entry entry = entries[next >> unused_bits];
        has_unknown_code |= entry.length == 0;
        const uint32_t rest = next << entry.length;
        const int32_t number = int32_t(rest >> 1 >> (31 - entry.bits));
        const bool is_positive = rest >> 31 != 0;
        in.skip(entry.length + entry.bits);
        value = std::clamp(value + (is_positive ? number : number - (1 << entry.bits) + 1), 0, highest);
        return uint16_t(value);
    };
    for (int32_t y = 0; y < layout.height; y += 2)
    {
        uint16_t * upper = mosaic + size_t(y) * size_t(layout.width) + stripe.x;
        uint16_t * lower = upper + layout.width;
        std::array<int32_t, 4> values = start;
        for (int32_t x = 0; x < stripe.width; x += 2)
        {
            upper[x] = add(values[0]);
            lower[x] = add(values[1]);
            upper[x + 1] = add(values[2]);
            lower[x + 1] = add(values[3]);
            if (x == 0)
                start = values;
        }
        if (has_unknown_code || in.missingBits())
            throw Error(Status::Corrupt, "damaged samples in a Panasonic file");
    }
}
}

Stripes readStripes(const Ifd & tags, const Layout & layout, uint64_t file_size)
{
    refuseUnknownModes(tags);
    Stripes result;
    result.codes = readCodes(tags);
    result.highest = int32_t(std::clamp<int64_t>(tags.value(0x003B), 0, UINT16_MAX));
    const auto prediction = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(tags.value(tag), 0, UINT16_MAX)); };
    result.start = {prediction(0x003C), prediction(0x003E), prediction(0x003D), prediction(0x003F)};

    const std::vector<uint32_t> offsets = readList<uint32_t>(tags, 0x0044), places = readList<uint32_t>(tags, 0x0045),
        bits = readList<uint32_t>(tags, 0x0046), widths = readList<uint16_t>(tags, 0x0047), heights = readList<uint16_t>(tags, 0x0048);
    const size_t count = size_t(std::clamp<int64_t>(tags.value(0x0042), 0, MOST_STRIPES + 1));
    if (count == 0 || count > MOST_STRIPES || std::min({offsets.size(), places.size(), bits.size(), widths.size(), heights.size()}) < count)
        throw Error(Status::Corrupt, "invalid number of stripes in a Panasonic file");
    const uint64_t least_bits = leastBitsOfSample(result.codes) * uint64_t(layout.height);
    int32_t x = 0;
    for (size_t i = 0; i < count; ++i)
    {
        const Stripe stripe{offsets[i], bits[i], x, int32_t(widths[i])};
        x += stripe.width;
        if (places[i] != uint32_t(stripe.x) || int32_t(heights[i]) != layout.height || layout.height % 2 || stripe.width == 0 || stripe.width % 2)
            throw Error(Status::Corrupt, "invalid stripes in a Panasonic file");
        if (stripe.offset + (stripe.bits + 7) / 8 > file_size || stripe.bits < least_bits * uint64_t(stripe.width))
            throw Error(Status::Corrupt, "truncated file");
        result.stripes.push_back(stripe);
    }
    if (x != layout.width)
        throw Error(Status::Corrupt, "invalid stripes in a Panasonic file");
    return result;
}

void decodeStripes(const Stripes & stripes, const Layout & layout, Reader & reader, uint16_t * mosaic)
{
    std::vector<std::vector<uint8_t>> data;
    for (const Stripe & stripe : stripes.stripes)
        data.push_back(reader.read(stripe.offset, (stripe.bits + 7) / 8));
    forEachInParallel(data.size(), MOST_THREADS, [&](size_t i) {
        turnBits(data[i]);
        decodeStripe(stripes, stripes.stripes[i], layout, data[i], mosaic);
    });
}

}
