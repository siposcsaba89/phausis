#pragma once

#include "bits.h"
#include "reader.h"

#include <algorithm>
#include <array>
#include <cstdlib>

/// The numbers and their code in compressed samples of Fujifilm, see docs/formats/raf-compressed.md.
namespace rawdecode::raf
{

/// Differences are stored in steps of 2 * half + 1.
class Step
{
public:
    Step(int bits, int half) :
        m_half(half),
        m_width(2 * half + 1),
        m_largest((1 << bits) - 1),
        m_codes((m_largest + 2 * half) / m_width + 1),
        m_long_bits(std::bit_width(uint32_t(m_codes - 1))),
        m_most_zeros(4 * bits - m_long_bits - 1),
        m_limits{3 * half + 18, 5 * half + 67, 7 * half + 276}
    {
    }

    int half() const { return m_half; }
    int codes() const { return m_codes; }
    int longBits() const { return m_long_bits; }
    int mostZeros() const { return m_most_zeros; }

    /// From -4 to 4.
    int level(int difference) const
    {
        const int size = std::abs(difference);
        const int level = (size > m_half) + (size >= m_limits[0]) + (size >= m_limits[1]) + (size >= m_limits[2]);
        return difference < 0 ? -level : level;
    }

    uint16_t sample(int prediction, int steps) const
    {
        int value = prediction + steps * m_width;
        if (value < -m_half)
            value += m_codes * m_width;
        else if (value > m_largest + m_half)
            value -= m_codes * m_width;
        return uint16_t(std::clamp(value, 0, m_largest));
    }

private:
    int m_half;
    int m_width;
    int m_largest;
    int m_codes;
    int m_long_bits;
    int m_most_zeros;
    std::array<int, 3> m_limits;
};

/// Learns how large the numbers of similar places are.
class Counter
{
public:
    Counter() = default;
    explicit Counter(const Step & step) : m_sum(uint32_t(std::max(2, (step.codes() + 32) / 64))) {}

    int lowBits() const
    {
        const int bits = std::max(0, std::bit_width(m_sum) - std::bit_width(m_count));
        return std::min(bits + (m_count << bits < m_sum), 15);
    }

    void learn(int number)
    {
        m_sum += uint32_t(std::abs(number));
        if (m_count == 64)
        {
            m_sum /= 2;
            m_count /= 2;
        }
        ++m_count;
    }

private:
    uint32_t m_sum = 0;
    uint32_t m_count = 1;
};

class NumberReader
{
public:
    explicit NumberReader(std::span<const uint8_t> data) : m_bits(data) {}

    int read(const Step & step, Counter & counter)
    {
        const uint32_t code = readCode(step, counter.lowBits());
        if (code >= uint32_t(step.codes()))
            throwCorrupt();
        const int number = int(code >> 1) ^ -int(code & 1);
        counter.learn(number);
        return number;
    }

    void checkEnd() const
    {
        if (m_bits.missingBits())
            throwCorrupt();
    }

private:
    static constexpr int WINDOW = BitReader<BitOrder::HighFirst>::MOST_BITS;

    [[noreturn]] static void throwCorrupt() { throw Error(Status::Corrupt, "damaged samples in a compressed RAF"); }

    uint32_t readCode(const Step & step, int low_bits)
    {
        const uint32_t window = m_bits.peek(WINDOW);
        const int zeros = std::countl_zero(window);
        const int size = zeros + 1 + low_bits;
        if (size > WINDOW || zeros >= step.mostZeros())
            return readLongCode(step, low_bits);
        m_bits.skip(size);
        const uint32_t behind_one = uint32_t(uint64_t(window) << (zeros + 1));
        return uint32_t(zeros) << low_bits | uint32_t(uint64_t(behind_one) >> (WINDOW - low_bits));
    }

    uint32_t readLongCode(const Step & step, int low_bits)
    {
        const int zeros = readZeros(step.mostZeros());
        return zeros < step.mostZeros() ? uint32_t(zeros) << low_bits | m_bits.take(low_bits) : m_bits.take(step.longBits()) + 1;
    }

    /// With the 1 behind them.
    int readZeros(int most)
    {
        for (int zeros = 0; zeros <= most; zeros += WINDOW)
        {
            const int more = std::countl_zero(m_bits.peek(WINDOW));
            if (zeros + more > most)
                break;
            m_bits.skip(std::min(more + 1, WINDOW));
            if (more < WINDOW)
                return zeros + more;
        }
        throwCorrupt();
    }

    BitReader<BitOrder::HighFirst> m_bits;
};

}
