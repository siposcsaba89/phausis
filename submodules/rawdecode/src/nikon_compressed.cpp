/*
 * Compressed raw data of Nikon cameras.
 *
 * Derived from nikon_load_raw() and nikon_read_curve() in src/decoders/decoders_dcraw.cpp of LibRaw 0.22.3:
 * Copyright 2019-2025 LibRaw LLC
 * LibRaw uses code from dcraw.c, copyright 1997-2018 by Dave Coffin.
 *
 * LibRaw is offered under the LGPL 2.1 or the CDDL 1.0. This file uses the second: it is subject to the terms of the
 * Common Development and Distribution License, version 1.0, and only under them it may be used. The text is in
 * licences/CDDL-1.0.txt of the module rawdecode.
 *
 * Changed for PixelLight in 2026 by Csaba Sipos: rewritten in C++23, reads from memory and checks all sizes.
 */
#include "nikon_compressed.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace rawdecode
{

namespace
{
struct Tree
{
    std::array<uint8_t, 16> counts; /// of the codes with 1, 2, 3 bits and so on
    std::array<uint8_t, 15> symbols; /// the length of the difference, and in the upper half the bits left out
};

/// 12 bits: lossy, the same behind the split, and lossless. Then 14 bits in the same order.
const Tree TREES[6] = {
    {{0, 1, 5, 1, 1, 1, 1, 1, 1, 2}, {5, 4, 3, 6, 2, 7, 1, 0, 8, 9, 11, 10, 12}},
    {{0, 1, 5, 1, 1, 1, 1, 1, 1, 2}, {0x39, 0x5A, 0x38, 0x27, 0x16, 5, 4, 3, 2, 1, 0, 11, 12, 12}},
    {{0, 1, 4, 2, 3, 1, 2}, {5, 4, 6, 3, 7, 2, 8, 1, 9, 0, 10, 11, 12}},
    {{0, 1, 4, 3, 1, 1, 1, 1, 1, 2}, {5, 6, 4, 7, 8, 3, 9, 2, 1, 0, 10, 11, 12, 13, 14}},
    {{0, 1, 5, 1, 1, 1, 1, 1, 1, 1, 2}, {8, 0x5C, 0x4B, 0x3A, 0x29, 7, 6, 5, 4, 3, 2, 1, 0, 13, 14}},
    {{0, 1, 4, 2, 2, 3, 1, 2}, {7, 6, 8, 5, 9, 4, 10, 3, 11, 12, 2, 0, 1, 13, 14}},
};
const int LOOKUP_BITS = 11;
const size_t SPLIT_OFFSET = 562;
const size_t LONG_HEADER = 2110;
const int32_t LARGEST_VALUE = 0x3FFF;

class Differences
{
public:
    explicit Differences(std::span<const uint8_t> data) : m_at(data.data()), m_end(data.data() + data.size()) {}

    void use(const Tree & tree)
    {
        size_t at = 0;
        size_t symbol = 0;
        for (int length = 1; length <= LOOKUP_BITS; ++length)
            for (int i = 0; i < tree.counts[size_t(length) - 1]; ++i, ++symbol)
                for (int repeat = 0; repeat < 1 << (LOOKUP_BITS - length) && at < m_codes.size(); ++repeat)
                    m_codes[at++] = {uint8_t(length), tree.symbols[std::min(symbol, tree.symbols.size() - 1)]};
        while (at < m_codes.size())
            m_codes[at++] = {LOOKUP_BITS, 0};
    }

    int32_t next()
    {
        if (m_count < LOOKUP_BITS + 16)
            fill();
        const Code code = m_codes[m_cache >> (64 - LOOKUP_BITS)];
        skip(code.length);
        const int length = code.symbol & 15;
        const int left_out = code.symbol >> 4;
        if (length == 0)
            return 0;
        const int stored = length - left_out;
        const int32_t bits = stored ? int32_t(m_cache >> (64 - stored)) : 0;
        skip(stored);
        const int32_t value = ((bits << 1) + 1) << left_out >> 1;
        return value & 1 << (length - 1) ? value : value - ((1 << length) - (left_out ? 0 : 1));
    }
private:
    struct Code
    {
        uint8_t length;
        uint8_t symbol;
    };

    void skip(int count)
    {
        m_cache <<= count;
        m_count -= count;
    }
    void fill()
    {
        for (; m_count <= 56; m_count += 8)
        {
            if (m_at < m_end)
                m_cache |= uint64_t(*m_at++) << (56 - m_count);
            else if (++m_missing > sizeof(m_cache))
                throw Error(Status::Corrupt, "truncated NEF image data");
        }
    }

    const uint8_t * m_at;
    const uint8_t * m_end;
    uint64_t m_cache = 0;
    int m_count = 0;
    size_t m_missing = 0;
    std::array<Code, 1 << LOOKUP_BITS> m_codes{};
};

struct Settings
{
    size_t tree = 0;
    int32_t split = 0; /// the first row with other codes, or 0
    int32_t start[2][2];
    std::vector<uint16_t> curve; /// empty: the values are final
};

Settings readSettings(const NikonTable & table, int bits)
{
    const auto number = [&](size_t at) {
        if (at + 2 > table.data.size())
            throw Error(Status::Corrupt, "damaged NEF compression table");
        return int32_t(u16(&table.data[at], table.order));
    };
    number(0);
    const uint8_t kind = table.data[0];
    const uint8_t version = table.data[1];
    size_t at = 2 + (kind == 0x49 || version == 0x58 ? LONG_HEADER : 0);
    Settings settings;
    settings.tree = (kind == 0x46 ? 2 : 0) + (bits == 14 ? 3 : 0);
    for (auto & row : settings.start)
        for (int32_t & value : row)
        {
            value = number(at);
            at += 2;
        }
    if (kind == 0x46)
        return settings;

    const int32_t count = number(at);
    at += 2;
    if (count < 2 || count > LARGEST_VALUE + 2)
        throw Error(Status::Corrupt, "damaged NEF compression table");
    const auto entry = [&](int32_t i) { return number(at + size_t(i) * 2); };
    const bool is_coarse = version == 0x40;
    int32_t size = 1 << bits;
    int32_t step = size / (count - 1);
    if (kind == 0x44 && (version == 0x20 || (is_coarse && step > 3)) && step > 0)
    {
        if (is_coarse)
        {
            step /= 4;
            size /= 4;
        }
        settings.split = number(SPLIT_OFFSET);
        settings.curve.resize(size_t(size));
        for (int32_t i = 0; i < size; ++i)
        {
            const int32_t rest = i % step;
            const int32_t before = std::min(i / step, count - 1);
            const int32_t after = std::min(before + 1, count - 1);
            settings.curve[size_t(i)] = uint16_t((entry(before) * (step - rest) + entry(after) * rest) / step);
        }
    }
    else
    {
        settings.curve.resize(size_t(count));
        for (int32_t i = 0; i < count; ++i)
            settings.curve[size_t(i)] = uint16_t(entry(i));
    }
    return settings;
}
}

void decodeNikon(std::span<const uint8_t> data, const NikonTable & table, int bits, int32_t width, int32_t height,
    uint16_t * mosaic)
{
    Settings settings = readSettings(table, bits);
    const int32_t largest = settings.curve.empty() ? LARGEST_VALUE : int32_t(settings.curve.size()) - 1;
    Differences differences(data);
    differences.use(TREES[settings.tree]);
    for (int32_t y = 0; y < height; ++y)
    {
        if (settings.split && y == settings.split)
            differences.use(TREES[settings.tree + 1]);
        int32_t * start = settings.start[y & 1];
        int32_t values[2];
        for (int32_t x = 0; x < width; ++x)
        {
            int32_t & value = values[x & 1];
            const int32_t difference = differences.next();
            value = x < 2 ? start[x] += difference : value + difference;
            const int32_t index = std::clamp(int32_t(int16_t(value)), 0, largest);
            *mosaic++ = settings.curve.empty() ? uint16_t(index) : settings.curve[size_t(index)];
        }
    }
}

}
