/*
 * Canon CR3 raw data (CRX), lossless and C-RAW.
 *
 * Derived from src/decoders/crx.cpp of LibRaw 0.22.3:
 * Copyright (C) 2018-2019 Alexey Danilchenko
 * Copyright (C) 2019 Alex Tutubalin, LibRaw LLC
 *
 * LibRaw is offered under the LGPL 2.1 or the CDDL 1.0. This file uses the second: it is subject to the terms of the
 * Common Development and Distribution License, version 1.0, and only under them it may be used. The text is in
 * licences/CDDL-1.0.txt of the module rawdecode.
 *
 * Changed for PixelLight in 2026 by Csaba Sipos: rewritten in C++23, reads from memory, checks all sizes, decodes tiles
 * and planes in threads, and converts encoding 3 in place.
 */
#include "crx.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>
#include "reader.h"

namespace rawdecode
{

namespace
{
const int PLANES = 4;
const int MAX_LEVELS = 3;
const int MARGIN = 4; /// the wavelet reads some values behind the end of a line
const int32_t MIN_TILE_SIDE = 22;
const int32_t MAX_PLANE_SIDE = 0x7FFF;
const int32_t MAX_STEP = 0x168000;
const int MAX_THREADS = 8;

const int32_t EXTRA_COEFFICIENTS[144] = {
    1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0,
    0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 1, 0, 1, 0,
    0, 0, 1, 2, 2, 1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 2, 2,
    1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 1, 0, 1, 0, 1, 2, 2, 2, 2, 1, 1, 1,
    1, 2, 2, 1, 1, 1, 1, 2, 2, 1, 1, 0, 1, 1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1};
const uint32_t STEPS[6] = {0x28, 0x2D, 0x33, 0x39, 0x40, 0x48};
const uint8_t RUN_BITS[32] = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                              4, 4, 5, 5, 6, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14, 15};

enum Neighbour
{
    ON_THE_RIGHT = 1,
    ON_THE_LEFT = 2,
    BELOW = 4,
    ABOVE = 8
};

[[noreturn]] void throwCorrupt()
{
    throw Error(Status::Corrupt, "damaged CR3 image data");
}

uint32_t big16(const uint8_t * p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t big32(const uint8_t * p) { return big16(p) << 16 | big16(p + 2); }

std::span<const uint8_t> part(std::span<const uint8_t> data, uint64_t offset, uint64_t size)
{
    if (offset > data.size() || size > data.size() - offset)
        throwCorrupt();
    return data.subspan(size_t(offset), size_t(size));
}

class BitStream
{
public:
    explicit BitStream(std::span<const uint8_t> data) : m_at(data.data()), m_end(data.data() + data.size()) {}

    uint32_t zeros()
    {
        uint32_t result = 0;
        if (m_count < 33)
            fill();
        while (m_cache == 0)
        {
            result += uint32_t(m_count);
            m_count = 0;
            fill();
        }
        const int leading = std::countl_zero(m_cache);
        m_cache = m_cache << leading << 1;
        m_count -= leading + 1;
        return result + uint32_t(leading);
    }
    /// At most 32.
    uint32_t bits(int count)
    {
        if (count == 0)
            return 0;
        if (m_count < count)
            fill();
        const uint32_t result = uint32_t(m_cache >> (64 - count));
        m_cache <<= count;
        m_count -= count;
        return result;
    }
private:
    void fill()
    {
        if (m_end - m_at >= 8)
        {
            uint64_t next;
            std::memcpy(&next, m_at, sizeof(next));
            if constexpr (std::endian::native == std::endian::little)
                next = std::byteswap(next);
            const int bytes = (64 - m_count) / 8;
            m_cache |= next >> m_count;
            if (m_count % 8)
                m_cache &= ~uint64_t(0) << (64 - m_count - bytes * 8);
            m_at += bytes;
            m_count += bytes * 8;
            return;
        }
        for (; m_count <= 56; m_count += 8)
        {
            if (m_at < m_end)
                m_cache |= uint64_t(*m_at++) << (56 - m_count);
            else if (++m_missing > 2 * sizeof(m_cache))
                throwCorrupt();
        }
    }

    const uint8_t * m_at;
    const uint8_t * m_end;
    uint64_t m_cache = 0; /// the next bits are at the top, and those behind them are 0
    int m_count = 0;
    size_t m_missing = 0;
};

/// The values of a damaged file may overflow. These wrap around, which is harmless.
int32_t add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t subtract(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t multiply(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
int32_t distance(int32_t a, int32_t b)
{
    const int32_t delta = subtract(a, b);
    return delta < 0 ? subtract(0, delta) : delta;
}
int32_t halfSum(int32_t a, int32_t b) { return add(a, b) >> 1; }
int32_t quarterSum(int32_t a, int32_t b) { return add(add(a, b), 2) >> 2; }

int32_t toSigned(uint32_t code)
{
    return -int32_t(code & 1) ^ int32_t(code >> 1);
}

uint32_t readCode(BitStream & stream, int32_t k, uint32_t longest, int escaped_bits)
{
    const uint32_t zeros = stream.zeros();
    return zeros >= longest ? stream.bits(escaped_bits) : stream.bits(k) | zeros << k;
}

int32_t nextK(int32_t k, int32_t code)
{
    return k - (code < (1 << k >> 1)) + ((code >> k) > 2) + ((code >> k) > 5);
}

int32_t nextK(int32_t k, int32_t code, int32_t largest)
{
    return std::min(nextK(k, code), largest);
}

/// From the values on the left, above it on the left, and above.
int32_t predict(int32_t left, int32_t corner, int32_t top)
{
    const int32_t delta = subtract(top, corner);
    const bool is_falling = delta < 0;
    if ((corner < left) != is_falling)
        return (left < top) != is_falling ? top : left;
    return add(left, delta);
}

/// Decodes the lines of one subband. A line has one more value at both ends.
class BandDecoder
{
public:
    enum class Mode
    {
        Predicted,
        Rounded, /// the same with a coarser step
        Direct /// the values are independent, only the lengths of their codes depend on the line above
    };

    BandDecoder(std::span<const uint8_t> data, int32_t width, int32_t height, Mode mode, int32_t rounding) :
        m_stream(data),
        m_width(width),
        m_height(height),
        m_mode(mode),
        m_rounding(rounding),
        m_rounding_bits(rounding > 1 ? std::bit_width(uint32_t(rounding)) : 1),
        m_above(size_t(width) + 2),
        m_line(size_t(width) + 2),
        m_lengths(mode == Mode::Direct ? size_t(width) + 1 : 0)
    {
    }

    BitStream & stream() { return m_stream; }

    void next(int32_t * out)
    {
        if (m_row >= m_height)
            throwCorrupt();
        std::swap(m_above, m_line);
        const bool is_first = m_row++ == 0;
        switch (m_mode)
        {
        case Mode::Predicted: is_first ? firstLine() : line(); break;
        case Mode::Rounded: is_first ? firstRoundedLine() : roundedLine(); break;
        case Mode::Direct: is_first ? firstDirectLine() : directLine(); break;
        }
        std::copy_n(m_line.begin() + 1, m_width, out);
    }
private:
    uint32_t code() { return readCode(m_stream, m_k, 41, 21); }

    /// How many of the following values, at most length, are the same as the one before.
    int32_t run(int32_t length)
    {
        if (!m_stream.bits(1))
            return 0;
        int32_t count = 1;
        while (m_stream.bits(1))
        {
            count += 1 << RUN_BITS[m_run];
            if (count > length)
            {
                count = length;
                break;
            }
            m_run = std::min(m_run + 1, 31);
            if (count == length)
                break;
        }
        if (count < length)
        {
            count += int32_t(m_stream.bits(RUN_BITS[m_run]));
            m_run = std::max(m_run - 1, 0);
            if (count > length)
                throwCorrupt();
        }
        return count;
    }

    /// Fills in the values from i to the end of the run, and returns the next place.
    int32_t repeat(int32_t i)
    {
        const int32_t count = run(m_width + 1 - i);
        std::fill_n(m_line.begin() + i, count, m_line[size_t(i) - 1]);
        return i + count;
    }

    void addCode(int32_t i, int32_t predicted)
    {
        const uint32_t value = code();
        m_line[size_t(i)] = add(predicted, toSigned(value));
        uint32_t size = value;
        if (i < m_width)
            size = (value + 2 * uint32_t(distance(m_above[size_t(i) + 1], m_above[size_t(i)]))) >> 1;
        m_k = nextK(m_k, int32_t(size), 15);
    }

    void line()
    {
        const int32_t * above = m_above.data();
        int32_t * line = m_line.data();
        line[0] = above[1];
        int32_t i = 1;
        while (i < m_width)
        {
            if (line[i - 1] == above[i] && line[i - 1] == above[i + 1])
            {
                i = repeat(i);
                if (i <= m_width)
                {
                    addCode(i, above[i]);
                    ++i;
                }
                continue;
            }
            addCode(i, predict(line[i - 1], above[i - 1], above[i]));
            ++i;
        }
        if (i == m_width)
            addCode(i, predict(line[i - 1], above[i - 1], above[i]));
        line[m_width + 1] = add(line[m_width], 1);
    }

    void firstLine()
    {
        int32_t * line = m_line.data();
        line[0] = 0;
        for (int32_t i = 1; i <= m_width; ++i)
        {
            if (line[i - 1] == 0 && i < m_width)
            {
                i = repeat(i);
                if (i > m_width)
                    break;
            }
            const uint32_t value = code();
            line[i] = add(line[i - 1], toSigned(value));
            m_k = nextK(m_k, int32_t(value), 15);
        }
        line[m_width + 1] = add(line[m_width], 1);
    }

    int32_t roundedDifference(uint32_t value) const
    {
        const int32_t code = toSigned(value);
        return m_rounding * 2 * code + (code >> 31);
    }

    void addRoundedCode(int32_t i, int32_t predicted)
    {
        const uint32_t value = code();
        m_line[size_t(i)] = add(predicted, roundedDifference(value));
        if (i == m_width)
        {
            m_k = nextK(m_k, int32_t(value), 15);
            return;
        }
        const int32_t delta = subtract(m_above[size_t(i) + 1], m_above[size_t(i)]);
        const int32_t steps = delta > 0 ? add(delta, m_rounding - 1) >> m_rounding_bits :
            subtract(m_rounding, delta) >> m_rounding_bits;
        m_k = nextK(m_k, int32_t((value + 2 * uint32_t(std::abs(steps))) >> 1), 15);
    }

    void roundedLine()
    {
        int32_t * above = m_above.data();
        int32_t * line = m_line.data();
        above[0] = above[1];
        line[0] = above[1];
        bool is_after_edge = false;
        int32_t i = 1;
        while (i < m_width)
        {
            const bool is_edge = distance(above[i + 1], above[i]) > m_rounding;
            if (is_edge || is_after_edge || distance(above[i - 1], line[i - 1]) > m_rounding)
            {
                addRoundedCode(i, predict(line[i - 1], above[i - 1], above[i]));
                is_after_edge = is_edge;
                ++i;
                continue;
            }
            i = repeat(i);
            if (i > m_width)
                break;
            addRoundedCode(i, above[i]);
            if (i < m_width)
                is_after_edge = distance(above[i + 1], above[i]) > m_rounding;
            ++i;
        }
        if (i == m_width)
            addRoundedCode(i, predict(line[i - 1], above[i - 1], above[i]));
        line[m_width + 1] = add(line[m_width], 1);
    }

    void firstRoundedLine()
    {
        int32_t * line = m_line.data();
        line[0] = 0;
        for (int32_t i = 1; i <= m_width; ++i)
        {
            int32_t before = line[i - 1];
            if (distance(before, 0) <= m_rounding && i < m_width)
            {
                i = repeat(i);
                if (i > m_width)
                    break;
                before = 0;
            }
            else if (i == m_width)
                before = 0;
            const uint32_t value = code();
            line[i] = add(before, roundedDifference(value));
            m_k = nextK(m_k, int32_t(value), 15);
        }
        line[m_width + 1] = add(line[m_width], 1);
    }

    void directLine()
    {
        const int32_t * above = m_above.data();
        int32_t * line = m_line.data();
        line[0] = 0;
        for (int32_t i = 1; i <= m_width; ++i)
        {
            uint32_t offset = 0;
            if (i < m_width && (above[i + 1] | above[i] | line[i - 1]) == 0)
            {
                const int32_t end = repeat(i);
                std::fill(m_lengths.begin() + i, m_lengths.begin() + end, 0);
                i = end;
                if (i > m_width)
                    break;
                offset = 1;
            }
            const uint32_t value = code();
            line[i] = toSigned(value + offset);
            m_k = nextK(m_k, int32_t(value));
            if (i < m_width && m_lengths[size_t(i) + 1] - m_k > 1)
                ++m_k;
            else
                m_k = std::min(m_k, 15);
            m_lengths[size_t(i)] = m_k;
        }
    }

    void firstDirectLine()
    {
        int32_t * line = m_line.data();
        line[0] = 0;
        for (int32_t i = 1; i <= m_width; ++i)
        {
            uint32_t offset = 0;
            if (line[i - 1] == 0 && i < m_width)
            {
                const int32_t end = repeat(i);
                std::fill(m_lengths.begin() + i, m_lengths.begin() + end, 0);
                i = end;
                if (i > m_width)
                    break;
                offset = 1;
            }
            const uint32_t value = code();
            line[i] = toSigned(value + offset);
            m_k = nextK(m_k, int32_t(value), 15);
            m_lengths[size_t(i)] = m_k;
        }
        line[m_width + 1] = 0;
    }

    BitStream m_stream;
    int32_t m_width;
    int32_t m_height;
    Mode m_mode;
    int32_t m_rounding;
    int32_t m_rounding_bits;
    int32_t m_row = 0;
    int32_t m_run = 0;
    int32_t m_k = 0;
    std::vector<int32_t> m_above;
    std::vector<int32_t> m_line;
    std::vector<int32_t> m_lengths; /// of the codes in the line above, from 1
};

uint32_t stepOf(int32_t q)
{
    const uint32_t step = STEPS[std::max(q % 6, 0)];
    return q / 6 >= 6 ? step << std::min(q / 6 - 6, 31) : step >> std::min(6 - q / 6, 31);
}

/// The steps for one level of the wavelet, one for 8 columns of the tile.
struct StepTable
{
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint32_t> steps;
};

struct Subband
{
    int32_t width = 0;
    int32_t height = 0;
    std::span<const uint8_t> data;
    bool has_changing_step = false;
    int32_t q = 0;
    uint32_t step_base = 0;
    uint32_t step_factor = 0;
    int32_t rows_before = 0; /// that overlap with the neighbour
    int32_t rows_after = 0;
    int32_t columns_before = 0;
    int32_t columns_after = 0;
    int32_t level_shift = 0;
};

struct Component
{
    bool is_predicted = false;
    int32_t rounding = 0;
    std::vector<Subband> bands; /// the lowest one, and then three for each level
};

struct Tile
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    unsigned neighbours = 0;
    std::vector<StepTable> steps; /// for each level, or empty
    std::array<Component, PLANES> components;
};

/// The lines of one subband with their real size.
class BandLines
{
public:
    BandLines(const Subband & band, const Component & component, bool is_lowest, const StepTable * steps) :
        line(size_t(band.width) + MARGIN), m_band(band), m_steps(steps), m_q(band.q)
    {
        using Mode = BandDecoder::Mode;
        const Mode mode = !component.is_predicted || !is_lowest ? Mode::Direct :
            component.rounding ? Mode::Rounded : Mode::Predicted;
        if (!band.data.empty())
            m_decoder.emplace_back(band.data, band.width, band.height, mode, component.rounding);
    }

    void next()
    {
        if (m_decoder.empty())
            return;
        BandDecoder & decoder = m_decoder.front();
        if (m_is_scaled && m_band.has_changing_step && !m_steps)
            updateStep(decoder.stream());
        decoder.next(line.data());
        const int32_t row = m_row++;
        if (m_steps)
            multiplyLine(row);
        else
        {
            const int32_t step = int32_t(stepOf(m_q));
            if (m_is_scaled && step != 1)
                for (int32_t i = 0; i < m_band.width; ++i)
                    line[size_t(i)] = multiply(line[size_t(i)], step);
        }
    }
    void leaveUnscaled() { m_is_scaled = false; }

    std::vector<int32_t> line;
private:
    void updateStep(BitStream & stream)
    {
        const uint32_t code = readCode(stream, m_k, 23, 8);
        m_q += toSigned(code);
        m_k = nextK(m_k, int32_t(code));
        if (m_k > 7)
            throwCorrupt();
    }

    void multiplyLine(int32_t row)
    {
        const int32_t inner_rows = m_band.height - m_band.rows_before - m_band.rows_after;
        const int32_t table_row = std::clamp(std::min(row - m_band.rows_before, inner_rows - 1), 0, m_steps->height - 1);
        const uint32_t * steps = &m_steps->steps[size_t(table_row) * size_t(m_steps->width)];
        const int32_t last = std::max(m_band.width - m_band.columns_after - m_band.columns_before - 1, 0);
        for (int32_t i = 0; i < m_band.width; ++i)
        {
            const int32_t column = std::clamp(i - m_band.columns_before, 0, last) >> m_band.level_shift;
            const uint32_t step = steps[std::min(column, m_steps->width - 1)];
            const int32_t factor = std::clamp(int32_t(m_band.step_base + ((step * m_band.step_factor) >> 3)), 1, MAX_STEP);
            line[size_t(i)] = multiply(line[size_t(i)], factor);
        }
    }

    const Subband & m_band;
    const StepTable * m_steps;
    std::vector<BandDecoder> m_decoder; /// one, or none when all values are 0
    int32_t m_row = 0;
    int32_t m_q;
    int32_t m_k = 0;
    bool m_is_scaled = true;
};

/// The 5/3 wavelet in one line, from its low and its high frequencies.
void joinHorizontally(int32_t * out, const int32_t * low, const int32_t * high, int32_t width, unsigned neighbours)
{
    if (width <= 1)
    {
        out[0] = low[0];
        return;
    }
    if (neighbours & ON_THE_LEFT)
    {
        out[0] = subtract(low[0], quarterSum(high[0], high[1]));
        ++high;
    }
    else
        out[0] = subtract(low[0], halfSum(high[0], 1));
    ++low;
    for (int32_t i = 0; i < width - 3; i += 2)
    {
        const int32_t next = subtract(low[0], quarterSum(high[0], high[1]));
        out[1] = add(high[0], halfSum(next, out[0]));
        out[2] = next;
        ++low;
        ++high;
        out += 2;
    }
    const bool is_odd = width & 1;
    if (!is_odd && !(neighbours & ON_THE_RIGHT))
    {
        out[1] = add(out[0], high[0]);
        return;
    }
    const int32_t next = subtract(low[0], neighbours & ON_THE_RIGHT ? quarterSum(high[0], high[1]) : halfSum(high[0], 1));
    out[1] = add(high[0], halfSum(next, out[0]));
    if (is_odd)
        out[2] = next;
}

/// One level of the wavelet. The lines come out one after another, and it asks for the lines below it as they are needed.
class WaveletLevel
{
public:
    WaveletLevel(const Tile & tile, const Component & component, int level, int32_t width, int32_t height) :
        m_width(width), m_height(height), m_neighbours(tile.neighbours), m_level(level)
    {
        const StepTable * steps = tile.steps.empty() ? nullptr : &tile.steps[size_t(level)];
        m_bands.reserve(4);
        for (int i = level ? 1 : 0; i < 4; ++i)
            m_bands.emplace_back(component.bands[size_t(3 * level + i)], component, level == 0 && i == 0, steps);
        for (std::vector<int32_t> & line : m_rows)
            line.resize(size_t(width) + MARGIN);
        for (std::vector<int32_t> & line : m_ready)
            line.resize(size_t(width) + MARGIN);
    }

    void start(WaveletLevel * below)
    {
        m_below = below;
        m_low = below ? below->line() : m_bands[0].line.data();
        if (!below)
            m_bands[0].next();
        std::vector<int32_t> & out = m_ready[size_t(m_position)];
        if (m_height <= 1)
        {
            high(1).next();
            joinHorizontally(out.data(), m_low, high(1).line.data(), m_width, m_neighbours);
            ++m_row;
            ++m_count;
            m_position = (m_position + 1) % READY;
            return;
        }
        for (int i = 1; i < 4; ++i)
            high(i).next();
        joinHorizontally(m_rows[0].data(), m_low, high(1).line.data(), m_width, m_neighbours);
        if (m_neighbours & ABOVE)
        {
            joinHorizontally(m_rows[1].data(), high(2).line.data(), high(3).line.data(), m_width, m_neighbours);
            high(3).next();
            high(2).next();
        }
        joinHorizontally(m_rows[2].data(), high(2).line.data(), high(3).line.data(), m_width, m_neighbours);
        const std::vector<int32_t> & before = m_neighbours & ABOVE ? m_rows[1] : m_rows[2];
        for (int32_t i = 0; i < m_width; ++i)
            out[size_t(i)] = subtract(m_rows[0][size_t(i)], quarterSum(before[size_t(i)], m_rows[2][size_t(i)]));
        decode();
        transform();
    }

    /// Reads what the next lines need.
    void decode()
    {
        if (m_count)
            return;
        const bool is_end = m_row >= m_height - 3 && !(m_neighbours & BELOW);
        if (is_end && !(m_height & 1))
            return;
        if (m_below)
            m_below->decode();
        else
            m_bands[0].next();
        high(1).next();
        if (is_end)
            return;
        high(2).next();
        high(3).next();
    }

    void transform()
    {
        if (m_count)
            return;
        const bool is_end = m_row >= m_height - 3;
        const std::vector<int32_t> & first = m_ready[size_t(m_position)];
        std::vector<int32_t> & second = m_ready[size_t((m_position + 1) % READY)];
        std::vector<int32_t> & third = m_ready[size_t((m_position + 2) % READY)];
        if (is_end && !(m_neighbours & BELOW) && !(m_height & 1))
        {
            for (int32_t i = 0; i < m_width; ++i)
                second[size_t(i)] = add(first[size_t(i)], m_rows[2][size_t(i)]);
            return advance(2);
        }
        if (m_below)
        {
            m_below->transform();
            m_low = m_below->line();
        }
        std::swap(m_rows[1], m_rows[2]);
        const std::vector<int32_t> & before = m_rows[1];
        joinHorizontally(m_rows[0].data(), m_low, high(1).line.data(), m_width, m_neighbours);
        const bool has_after = !is_end || m_neighbours & BELOW;
        if (has_after)
            joinHorizontally(m_rows[2].data(), high(2).line.data(), high(3).line.data(), m_width, m_neighbours);
        const std::vector<int32_t> & after = has_after ? m_rows[2] : before;
        for (int32_t i = 0; i < m_width; ++i)
        {
            const int32_t next = subtract(m_rows[0][size_t(i)], quarterSum(before[size_t(i)], after[size_t(i)]));
            second[size_t(i)] = add(before[size_t(i)], halfSum(next, first[size_t(i)]));
            third[size_t(i)] = next;
        }
        advance(is_end && m_height & 1 ? 3 : 2);
    }

    const int32_t * line()
    {
        const int32_t * result = m_ready[size_t(((m_position - m_count) % READY + READY) % READY)].data();
        --m_count;
        return result;
    }
private:
    static constexpr int READY = 5;

    BandLines & high(int i) { return m_bands[size_t(m_level ? i - 1 : i)]; }

    void advance(int lines)
    {
        m_count += lines;
        m_row += lines;
        m_position = (m_position + lines) % READY;
    }

    int32_t m_width;
    int32_t m_height;
    unsigned m_neighbours;
    int m_level;
    WaveletLevel * m_below = nullptr;
    const int32_t * m_low = nullptr;
    std::vector<BandLines> m_bands;
    std::array<std::vector<int32_t>, 3> m_rows; /// low frequencies, and the high ones above and below them
    std::array<std::vector<int32_t>, READY> m_ready;
    int32_t m_row = 0;
    int m_count = 0;
    int m_position = 0;
};

class Header
{
public:
    explicit Header(std::span<const uint8_t> data) : m_data(data) {}

    /// The next block, without its two-byte mark and its length.
    std::span<const uint8_t> block(uint32_t & mark)
    {
        const uint8_t * head = part(m_data, m_at, 4).data();
        mark = big16(head);
        const uint32_t size = big16(head + 2);
        const auto content = part(m_data, m_at + 4, size);
        m_at += 4 + size;
        if (size != 8 && size != 16)
            throwCorrupt();
        return content;
    }
private:
    std::span<const uint8_t> m_data;
    size_t m_at = 0;
};

/// The offset and the size of the data in relation to what surrounds it.
struct Range
{
    uint64_t offset = 0;
    uint64_t size = 0;
};

Subband readSubband(Header & header, int number, std::span<const uint8_t> data, uint64_t & offset)
{
    uint32_t mark = 0;
    const auto block = header.block(mark);
    if (!(mark == 0xFF03 && block.size() == 8) && !(mark == 0xFF13 && block.size() == 16))
        throwCorrupt();
    if (block[4] >> 4 != number)
        throwCorrupt();
    const uint32_t size = big32(&block[0]);
    Subband band;
    uint32_t unused = 0;
    if (mark == 0xFF03)
    {
        const uint32_t bits = big32(&block[4]);
        unused = bits & 0x7FFFF;
        band.has_changing_step = bits & 0x8000000;
        band.q = int32_t(bits >> 19 & 0xFF);
    }
    else
    {
        if (big16(&block[4]) & 0xFFF || big16(&block[14]))
            throw Error(Status::Unsupported, "unknown kind of CR3 image data");
        band.step_factor = big16(&block[6]);
        band.step_base = big32(&block[8]);
        unused = big16(&block[12]);
    }
    if (unused > size)
        throwCorrupt();
    band.data = part(data, offset, size - unused);
    offset += size;
    return band;
}

/// The subbands of tiles with neighbours have some more values at these sides.
void setSizes(const CrxHeader & header, const Tile & tile, std::vector<Subband> & bands)
{
    const auto extra = [&](int32_t side, unsigned neighbour, int index) {
        return tile.neighbours & neighbour ? EXTRA_COEFFICIENTS[0x30 * (header.levels - 1) + 6 * (side & 7) + index] : 0;
    };
    const int32_t before_x = tile.neighbours & ON_THE_LEFT ? 1 : 0;
    const int32_t before_y = tile.neighbours & ABOVE ? 1 : 0;
    int32_t width = tile.width;
    int32_t height = tile.height;
    for (int level = 0; level < header.levels; ++level)
    {
        const int32_t odd_x = width & 1;
        const int32_t odd_y = height & 1;
        width = (width + odd_x) / 2;
        height = (height + odd_y) / 2;
        const int32_t high_x = extra(tile.width, ON_THE_RIGHT, 2 * level);
        const int32_t low_x = extra(tile.width, ON_THE_RIGHT, 2 * level + 1);
        const int32_t high_y = extra(tile.height, BELOW, 2 * level);
        const int32_t low_y = extra(tile.height, BELOW, 2 * level + 1);
        const size_t first = size_t(3 * (header.levels - 1 - level) + 1);
        for (size_t i = 0; i < 3; ++i)
        {
            Subband & band = bands[first + i];
            const bool is_high_x = i != 1;
            const bool is_high_y = i != 0;
            band.columns_before = is_high_x ? before_x : 0;
            band.columns_after = is_high_x ? high_x : low_x;
            band.rows_before = is_high_y ? before_y : 0;
            band.rows_after = is_high_y ? high_y : low_y;
            band.width = width + band.columns_before + band.columns_after - (is_high_x ? odd_x : 0);
            band.height = height + band.rows_before + band.rows_after - (is_high_y ? odd_y : 0);
            band.level_shift = 2 - level;
        }
    }
    Subband & lowest = bands[0];
    if (header.levels)
    {
        lowest.columns_after = extra(tile.width, ON_THE_RIGHT, 2 * header.levels - 1);
        lowest.rows_after = extra(tile.height, BELOW, 2 * header.levels - 1);
        lowest.level_shift = 3 - header.levels;
    }
    lowest.width = width + lowest.columns_after;
    lowest.height = height + lowest.rows_after;
}

std::vector<StepTable> readSteps(const CrxHeader & header, const Tile & tile, std::span<const uint8_t> data)
{
    const int32_t width = (tile.width + 7) / 8;
    const int32_t height = (tile.height + 1) / 2;
    std::vector<int32_t> table(size_t(width) * size_t(height));
    std::vector<int32_t> above(size_t(width) + 2);
    std::vector<int32_t> line(size_t(width) + 2);
    BitStream stream(data);
    int32_t k = 0;
    for (int32_t y = 0; y < height; ++y)
    {
        std::swap(above, line);
        line[0] = y ? above[1] : 0;
        for (size_t x = 1; x <= size_t(width); ++x)
        {
            const uint32_t code = readCode(stream, k, 23, 8);
            line[x] = add(y ? predict(line[x - 1], above[x - 1], above[x]) : line[x - 1], toSigned(code));
            const bool has_next = y && x < size_t(width);
            k = nextK(k, int32_t(has_next ? (code + 2 * uint32_t(distance(above[x + 1], above[x]))) >> 1 : code), 7);
            table[size_t(y) * size_t(width) + x - 1] = add(line[x], 4);
        }
        line[size_t(width) + 1] = add(line[size_t(width)], 1);
    }

    std::vector<StepTable> result(size_t(header.levels));
    for (int level = 0; level < header.levels; ++level)
    {
        StepTable & steps = result[size_t(level)];
        const int32_t rows = 1 << (header.levels - 1 - level);
        steps.width = width;
        steps.height = (tile.height + 2 * rows - 1) / (2 * rows);
        steps.steps.resize(size_t(width) * size_t(steps.height));
        for (int32_t y = 0; y < steps.height; ++y)
            for (int32_t x = 0; x < width; ++x)
            {
                int32_t sum = 0;
                for (int32_t i = 0; i < rows; ++i)
                    sum = add(sum, table[size_t(std::min(y * rows + i, height - 1)) * size_t(width) + size_t(x)]);
                steps.steps[size_t(y) * size_t(width) + size_t(x)] = stepOf(sum / rows);
            }
    }
    return result;
}

std::vector<Tile> readTiles(const CrxHeader & header, std::span<const uint8_t> data)
{
    const int32_t width = header.width / 2;
    const int32_t height = header.height / 2;
    const int32_t tile_width = header.tile_width / 2;
    const int32_t tile_height = header.tile_height / 2;
    if (tile_width < MIN_TILE_SIDE || tile_height < MIN_TILE_SIDE || width > MAX_PLANE_SIDE || height > MAX_PLANE_SIDE)
        throwCorrupt();
    const int32_t columns = (width + tile_width - 1) / tile_width;
    const int32_t rows = (height + tile_height - 1) / tile_height;
    if (columns > 255 || rows > 255 || width - tile_width * (columns - 1) < MIN_TILE_SIDE ||
        height - tile_height * (rows - 1) < MIN_TILE_SIDE)
        throwCorrupt();

    Header blocks(part(data, 0, header.header_size));
    const auto content = data.subspan(header.header_size);
    std::vector<Tile> tiles(size_t(columns) * size_t(rows));
    uint64_t tile_offset = 0;
    for (size_t number = 0; number < tiles.size(); ++number)
    {
        Tile & tile = tiles[number];
        const int32_t column = int32_t(number) % columns;
        const int32_t row = int32_t(number) / columns;
        tile.x = column * tile_width;
        tile.y = row * tile_height;
        tile.width = std::min(tile_width, width - tile.x);
        tile.height = std::min(tile_height, height - tile.y);
        tile.neighbours = (column + 1 < columns ? ON_THE_RIGHT : 0) | (column ? ON_THE_LEFT : 0) |
            (row + 1 < rows ? BELOW : 0) | (row ? ABOVE : 0);

        uint32_t mark = 0;
        const auto block = blocks.block(mark);
        const bool has_steps = block.size() == 16;
        if ((mark != 0xFF01 || has_steps) && mark != 0xFF11)
            throwCorrupt();
        if (big16(&block[4]) != number || big16(&block[6]) != (has_steps ? 0x4000u : 0u))
            throwCorrupt();
        const uint32_t tile_size = big32(&block[0]);
        const auto tile_data = part(content, tile_offset, tile_size);
        tile_offset += tile_size;
        uint64_t offset = 0;
        if (has_steps)
        {
            if (big16(&block[14]))
                throwCorrupt();
            const uint32_t steps_size = big32(&block[8]);
            offset = uint64_t(steps_size) + big16(&block[12]);
            if (header.version == 0x200)
            {
                if (!header.levels)
                    throwCorrupt();
                tile.steps = readSteps(header, tile, part(tile_data, 0, steps_size));
            }
        }
        for (int plane = 0; plane < PLANES; ++plane)
        {
            const auto component_block = blocks.block(mark);
            if ((mark != 0xFF02 && mark != 0xFF12) || component_block.size() != 8)
                throwCorrupt();
            const uint32_t flags = component_block[4];
            if (flags >> 4 != uint32_t(plane) || big32(&component_block[4]) & 0xFFFFFF)
                throwCorrupt();
            Component & component = tile.components[size_t(plane)];
            component.is_predicted = flags & 8;
            if (const uint32_t rounding = flags >> 1 & 3)
            {
                if (header.levels || !component.is_predicted)
                    throwCorrupt();
                component.rounding = 1 << (rounding - 1);
            }
            const uint32_t size = big32(&component_block[0]);
            const auto component_data = part(tile_data, offset, size);
            offset += size;
            uint64_t band_offset = 0;
            for (int i = 0; i < 3 * header.levels + 1; ++i)
                component.bands.push_back(readSubband(blocks, i, component_data, band_offset));
            setSizes(header, tile, component.bands);
            if (header.version != 0x200)
                for (Subband & band : component.bands)
                    band.rows_before = band.rows_after = band.columns_before = band.columns_after = band.level_shift = 0;
        }
    }
    return tiles;
}

/// Calls the function with every line of the tile.
template <typename F>
void decodeComponent(const CrxHeader & header, const Tile & tile, const Component & component, F output)
{
    if (!header.levels)
    {
        BandLines lines(component.bands[0], component, true, nullptr);
        lines.leaveUnscaled();
        for (int32_t y = 0; y < tile.height; ++y)
        {
            lines.next();
            output(y, lines.line.data());
        }
        return;
    }
    std::vector<WaveletLevel> levels;
    levels.reserve(size_t(header.levels));
    for (int level = 0; level < header.levels; ++level)
    {
        const bool is_last = level == header.levels - 1;
        const size_t next = size_t(3 * level + 4);
        levels.emplace_back(tile, component, level, is_last ? tile.width : component.bands[next + 1].width,
            is_last ? tile.height : component.bands[next].height);
    }
    for (size_t i = 0; i < levels.size(); ++i)
        levels[i].start(i ? &levels[i - 1] : nullptr);
    for (int32_t y = 0; y < tile.height; ++y)
    {
        levels.back().decode();
        levels.back().transform();
        output(y, levels.back().line());
    }
}

/// Calls the function with every number below count, and throws again what one of them has thrown.
template <typename F>
void inParallel(size_t count, F function)
{
    std::atomic<size_t> next = 0;
    std::exception_ptr failure;
    std::mutex mutex;
    const auto work = [&] {
        for (size_t i = next++; i < count; i = next++)
        {
            try
            {
                function(i);
            }
            catch (...)
            {
                const std::lock_guard lock(mutex);
                failure = std::current_exception();
                next = count;
            }
        }
    };
    {
        std::vector<std::jthread> threads;
        const size_t others = std::min<size_t>({count, std::max(std::thread::hardware_concurrency(), 1u), MAX_THREADS}) - 1;
        for (size_t i = 0; i < others; ++i)
            threads.emplace_back(work);
        work();
    }
    if (failure)
        std::rethrow_exception(failure);
}

/// Where the four planes, which are red, two times green, and blue, are in each cell.
std::array<size_t, PLANES> planeOffsets(const CrxHeader & header)
{
    const size_t row = size_t(header.width);
    switch (header.cfa_layout)
    {
    case 0: return {0, 1, row, row + 1};
    case 1: return {1, 0, row + 1, row};
    case 2: return {row, row + 1, 0, 1};
    default: return {row + 1, row, 1, 0};
    }
}

/// In encoding 3 the planes hold a brightness and three colour differences.
void toColours(const CrxHeader & header, uint16_t * cells)
{
    const std::array<size_t, PLANES> at = planeOffsets(header);
    const int32_t median = (1 << (header.median_bits - 1)) << 10;
    const int32_t largest = (1 << header.median_bits) - 1;
    for (int32_t x = 0; x < header.width; x += 2)
    {
        uint16_t * cell = cells + x;
        const int32_t brightness = median + (int16_t(cell[at[0]]) << 10);
        const int32_t p1 = int16_t(cell[at[1]]);
        const int32_t p2 = int16_t(cell[at[2]]);
        const int32_t p3 = int16_t(cell[at[3]]);
        const int32_t exact = brightness - 168 * p1 - 585 * p3;
        const int32_t half = ((std::abs(exact) + 512) >> 9) & ~1;
        const int32_t green = exact < 0 ? -half : half;
        const auto store = [&](size_t plane, int32_t value) {
            cell[at[plane]] = uint16_t(std::clamp(value, 0, largest));
        };
        store(0, (brightness + 1510 * p3 + 512) >> 10);
        store(1, (p2 + green + 1) >> 1);
        store(2, (green - p2 + 1) >> 1);
        store(3, (brightness + 1927 * p1 + 512) >> 10);
    }
}
}

CrxHeader readCrxHeader(std::span<const uint8_t> box)
{
    if (box.size() < 33)
        throwCorrupt();
    CrxHeader header;
    header.version = big16(&box[4]);
    const auto side = [&](size_t at) { return int32_t(std::min<uint32_t>(big32(&box[at]), 0x10000)); };
    header.width = side(8);
    header.height = side(12);
    header.tile_width = side(16);
    header.tile_height = side(20);
    header.bits = box[24];
    const int planes = box[25] >> 4;
    header.cfa_layout = box[25] & 15;
    header.encoding = box[26] >> 4;
    header.levels = box[26] & 15;
    header.header_size = big32(&box[28]);
    header.median_bits = header.bits;
    if (box[32] >> 7 && box.size() > 84 && box[56] >> 6 & 1)
        header.median_bits = box[84];

    const bool is_known = (header.version == 0x100 || header.version == 0x200) && planes == PLANES &&
        (header.encoding == 0 || header.encoding == 3) && header.levels <= MAX_LEVELS && header.cfa_layout <= 3 &&
        header.bits > 8 && header.bits <= 14 && header.median_bits > 8 && header.median_bits <= 14;
    if (!is_known)
        throw Error(Status::Unsupported, "unknown kind of CR3 image data");
    if ((header.width | header.height | header.tile_width | header.tile_height) & 1 || header.tile_width > header.width ||
        header.tile_height > header.height || header.width <= 0 || header.height <= 0)
        throwCorrupt();
    return header;
}

void decodeCrx(const CrxHeader & header, std::span<const uint8_t> data, uint16_t * mosaic)
{
    const std::vector<Tile> tiles = readTiles(header, data);
    const std::array<size_t, PLANES> at = planeOffsets(header);
    const bool is_brightness = header.encoding == 3;
    const int32_t median = is_brightness ? 0 : 1 << (header.bits - 1);
    const int32_t smallest = is_brightness ? std::numeric_limits<int32_t>::min() : 0;
    const int32_t largest = is_brightness ? std::numeric_limits<int32_t>::max() : (1 << header.bits) - 1;
    inParallel(tiles.size() * PLANES, [&](size_t i) {
        const Tile & tile = tiles[i / PLANES];
        const size_t plane = i % PLANES;
        decodeComponent(header, tile, tile.components[plane], [&](int32_t y, const int32_t * line) {
            uint16_t * out = mosaic + size_t(tile.y + y) * 2 * size_t(header.width) + size_t(tile.x) * 2 + at[plane];
            for (int32_t x = 0; x < tile.width; ++x)
                out[x * 2] = uint16_t(std::clamp(add(median, line[x]), smallest, largest));
        });
    });
    if (is_brightness)
        inParallel(size_t(header.height / 2), [&](size_t row) {
            toColours(header, mosaic + row * 2 * size_t(header.width));
        });
}

}
