#include "rw2_differences.h"

#include <algorithm>

namespace rawdecode::rw2
{

namespace
{
const int STEP_BITS[] = {0, 1, 2, 4};
const int DIRECT_STEP = 4; /// with it a number is no difference
const int OFFSET = 15; /// of all samples of RawFormat 6

/// Even and odd samples have different colours.
struct Colour
{
    int value = 0;
    bool has_started = false;
};

/// Each colour begins with a whole value of 12 bits, whose lower ones are missing when the upper ones are 0.
void decodeBlock(Block block, uint16_t * out)
{
    Colour colours[2];
    int step = 0;
    for (int i = 0; i < DIFFERENCE_SAMPLES; ++i)
    {
        if (i % 3 == 2)
            step = STEP_BITS[block.take(2)];
        Colour & colour = colours[i & 1];
        const int code = block.take(8);
        const bool is_last_of_colour = i >= DIFFERENCE_SAMPLES - 2;
        if (colour.has_started)
        {
            if (code)
            {
                int lowest = colour.value - (128 << step);
                if (lowest < 0 || step == DIRECT_STEP)
                    lowest &= (1 << step) - 1;
                colour.value = lowest + (code << step);
            }
        }
        else if (code || is_last_of_colour)
        {
            colour.value = code << 4 | block.take(4);
            colour.has_started = true;
        }
        out[i] = uint16_t(colour.value);
    }
}

void decodeWideBlock(Block block, int bits, int samples, uint16_t * out)
{
    const int difference_bits = bits == 12 ? 8 : 10;
    Colour colours[2];
    int step = 0;
    for (int i = 0; i < samples; ++i)
    {
        if (i % 3 == 2)
            step = STEP_BITS[block.take(2)];
        Colour & colour = colours[i & 1];
        const int code = block.take(i < 2 ? bits : difference_bits);
        if (colour.has_started)
        {
            const int middle = 1 << (step + difference_bits - 1);
            const bool is_difference = step != DIRECT_STEP && colour.value > middle;
            colour.value = (code << step) + (is_difference ? colour.value - middle : 0);
        }
        else
            colour.value = code;
        colour.has_started |= code != 0;
        out[i] = uint16_t(std::max(colour.value - OFFSET, 0));
    }
}

auto checkRows(const Layout & layout, int highest)
{
    return [&picture = layout.picture, highest](int32_t y, const uint16_t * row) {
        const bool is_in_picture = y >= picture.y && y < picture.y + picture.height;
        if (is_in_picture && std::ranges::max(std::span(row + picture.x, size_t(picture.width))) > highest)
            throw Error(Status::Corrupt, "damaged samples in a Panasonic file");
    };
}
}

void decodeDifferences(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic)
{
    const int highest = 4098; /// rounding goes beyond 12 bits
    decodeRows(layout, DIFFERENCE_SAMPLES, mosaic, [&](uint64_t number, uint16_t * out) {
        decodeBlock(blockInSections(data, number), out);
    }, checkRows(layout, highest));
}

int wideDifferenceSamples(int bits)
{
    return bits == 12 ? 14 : 11;
}

void decodeWideDifferences(const Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic)
{
    const int samples = wideDifferenceSamples(layout.bits);
    decodeRows(layout, samples, mosaic, [&](uint64_t number, uint16_t * out) {
        decodeWideBlock(blockAt(data, number), layout.bits, samples, out);
    }, checkRows(layout, (1 << layout.bits) - 1));
}

}
