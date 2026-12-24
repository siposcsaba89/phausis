#pragma once

#include "rw2_blocks.h"

#include <array>
#include <vector>

namespace rawdecode::rw2
{

struct Stripe
{
    uint64_t offset = 0;
    uint64_t bits = 0;
    int32_t x = 0;
    int32_t width = 0;
};

/// Tells from the next bits how long a code is and how many bits the difference behind it has.
struct DifferenceCodes
{
    struct Entry
    {
        uint8_t length = 0; /// 0: there is no such code
        uint8_t bits = 0;
    };
    std::vector<Entry> entries;
    int most_bits = 0; /// of a code
};

/// RawFormat 8: upright stripes with differences in codes of variable length, without loss.
struct Stripes
{
    std::vector<Stripe> stripes;
    DifferenceCodes codes;
    std::array<int32_t, 4> start{}; /// of the predictions, in the order of the stream
    int32_t highest = 0;
};

/// Throws when the tags make no sense or ask for something that no known camera uses.
Stripes readStripes(const Ifd & tags, const Layout & layout, uint64_t file_size);
void decodeStripes(const Stripes & stripes, const Layout & layout, Reader & reader, uint16_t * mosaic);

}
