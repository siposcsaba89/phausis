#include "rw2_differences.h"
#include "parallel.h"

#include <algorithm>

namespace rawdecode::rw2
{

namespace
{
const int BLOCK_SAMPLES = 14;
const uint64_t BLOCK_SIZE = 16;
const uint64_t SECTION_SIZE = 0x4000;
const uint64_t SECTION_START = 0x1FF8; /// where the first block of a section begins. The rest goes on at its first byte
const uint16_t HIGHEST_SAMPLE = 4098; /// rounding can go beyond 12 bits
const int32_t ROWS_OF_A_TASK = 32;
const size_t MOST_THREADS = 16;

uint64_t u64(const uint8_t * p)
{
    return uint64_t(u32(p)) | uint64_t(u32(p + 4)) << 32;
}

/// One number of 128 bits, read from its highest bit on.
class Block
{
public:
    Block(std::span<const uint8_t> data, uint64_t number)
    {
        const uint64_t at = number * BLOCK_SIZE;
        const uint8_t * section = data.data() + at / SECTION_SIZE * SECTION_SIZE;
        m_low = u64(section + (at + SECTION_START) % SECTION_SIZE);
        m_high = u64(section + (at + 8 + SECTION_START) % SECTION_SIZE);
    }

    int take(int bits)
    {
        const int value = int(m_high >> (64 - bits));
        m_high = m_high << bits | m_low >> (64 - bits);
        m_low <<= bits;
        return value;
    }

private:
    uint64_t m_high, m_low;
};

/// Even and odd samples have different colours. Each begins with a whole value, then come differences in steps of 1, 2, 4 or 16.
void decodeBlock(Block block, uint16_t * out)
{
    struct Colour
    {
        int value = 0;
        bool has_started = false;
    } colours[2];
    const int step_bits[] = {0, 1, 2, 4};
    int step = 0;
    for (int i = 0; i < BLOCK_SAMPLES; ++i)
    {
        if (i % 3 == 2)
            step = step_bits[block.take(2)];
        Colour & colour = colours[i & 1];
        const int code = block.take(8);
        const bool is_last_of_colour = i >= BLOCK_SAMPLES - 2;
        if (colour.has_started)
        {
            if (code)
            {
                int lowest = colour.value - (128 << step);
                if (lowest < 0 || step == 4)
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
}

uint64_t differencesSize(int32_t width, int32_t height)
{
    const uint64_t blocks = uint64_t(width / BLOCK_SAMPLES) * uint64_t(height);
    return (blocks * BLOCK_SIZE + SECTION_SIZE - 1) / SECTION_SIZE * SECTION_SIZE;
}

void decodeDifferences(std::span<const uint8_t> data, int32_t width, int32_t height, const Rect & picture, uint16_t * mosaic)
{
    if (width % BLOCK_SAMPLES || data.size() < differencesSize(width, height))
        throw Error(Status::Corrupt, "invalid size of the samples in a Panasonic file");
    const int32_t blocks = width / BLOCK_SAMPLES;
    const size_t tasks = size_t((height + ROWS_OF_A_TASK - 1) / ROWS_OF_A_TASK);
    forEachInParallel(tasks, MOST_THREADS, [&](size_t task) {
        const int32_t first = int32_t(task) * ROWS_OF_A_TASK;
        for (int32_t y = first; y < std::min(first + ROWS_OF_A_TASK, height); ++y)
        {
            uint16_t * row = mosaic + size_t(y) * size_t(width);
            for (int32_t i = 0; i < blocks; ++i)
                decodeBlock(Block(data, uint64_t(y) * uint64_t(blocks) + uint64_t(i)), row + i * BLOCK_SAMPLES);
            const bool is_in_picture = y >= picture.y && y < picture.y + picture.height;
            if (is_in_picture && std::ranges::max(std::span(row + picture.x, size_t(picture.width))) > HIGHEST_SAMPLE)
                throw Error(Status::Corrupt, "damaged samples in a Panasonic file");
        }
    });
}

}
