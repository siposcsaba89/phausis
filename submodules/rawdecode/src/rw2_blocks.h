#pragma once

#include "parallel.h"
#include "reader.h"

#include <span>

namespace rawdecode::rw2
{

struct Layout
{
    int32_t width = 0;
    int32_t height = 0;
    int bits = 0;
    Rect picture;
};

const uint64_t BLOCK_SIZE = 16;
const uint64_t SECTION_SIZE = 0x4000;
const uint64_t SECTION_START = 0x1FF8; /// where the first block of a section begins. The rest goes on at its first byte

/// A number of 128 bits that holds the samples of some neighbours in a row.
struct Block
{
    uint64_t low, high;

    /// From the highest bit on, less than 64 at once.
    int take(int bits)
    {
        const int value = int(high >> (64 - bits));
        high = high << bits | low >> (64 - bits);
        low <<= bits;
        return value;
    }
};

inline uint64_t u64(const uint8_t * p) { return uint64_t(u32(p)) | uint64_t(u32(p + 4)) << 32; }

inline Block blockAt(std::span<const uint8_t> data, uint64_t number)
{
    const uint8_t * p = data.data() + number * BLOCK_SIZE;
    return {u64(p), u64(p + 8)};
}

/// The same, in data that is stored in turned sections.
inline Block blockInSections(std::span<const uint8_t> data, uint64_t number)
{
    const uint64_t at = number * BLOCK_SIZE;
    const uint8_t * section = data.data() + at / SECTION_SIZE * SECTION_SIZE;
    return {u64(section + (at + SECTION_START) % SECTION_SIZE), u64(section + (at + 8 + SECTION_START) % SECTION_SIZE)};
}

inline uint64_t blocksSize(const Layout & layout, int samples)
{
    return uint64_t(layout.width / samples) * uint64_t(layout.height) * BLOCK_SIZE;
}
inline uint64_t sectionsSize(const Layout & layout, int samples)
{
    return (blocksSize(layout, samples) + SECTION_SIZE - 1) / SECTION_SIZE * SECTION_SIZE;
}

/// Calls decodeBlock(number, out) for all blocks and finishRow(y, row) after each row, on several threads.
template <typename DecodeBlock, typename FinishRow>
void decodeRows(const Layout & layout, int samples, uint16_t * mosaic, DecodeBlock decodeBlock, FinishRow finishRow)
{
    const int32_t rows_of_a_task = 32;
    const size_t most_threads = 16;
    const int32_t blocks = layout.width / samples;
    const size_t tasks = size_t((layout.height + rows_of_a_task - 1) / rows_of_a_task);
    forEachInParallel(tasks, most_threads, [&](size_t task) {
        const int32_t first = int32_t(task) * rows_of_a_task;
        for (int32_t y = first; y < std::min(first + rows_of_a_task, layout.height); ++y)
        {
            uint16_t * row = mosaic + size_t(y) * size_t(layout.width);
            for (int32_t i = 0; i < blocks; ++i)
                decodeBlock(uint64_t(y) * uint64_t(blocks) + uint64_t(i), row + i * samples);
            finishRow(y, row);
        }
    });
}

}
