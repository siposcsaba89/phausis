#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace rawdecode
{

/// Which end of a byte comes first in the stream.
enum class BitOrder
{
    HighFirst,
    LowFirst
};

/// Reads zeros behind the end of the data and counts them.
template <BitOrder ORDER>
class BitReader
{
public:
    static constexpr int MOST_BITS = 32; /// of one call

    /// The data must outlive this object.
    explicit BitReader(std::span<const uint8_t> data) : m_at(data.data()), m_end(data.data() + data.size()) {}

    uint32_t peek(int count)
    {
        if (m_count < count)
            fill();
        if constexpr (ORDER == BitOrder::HighFirst)
            return uint32_t(m_bits >> 1 >> (63 - count));
        else
            return uint32_t(m_bits & ((uint64_t(1) << count) - 1));
    }
    /// Not more than the last peek().
    void skip(int count)
    {
        if constexpr (ORDER == BitOrder::HighFirst)
            m_bits <<= count;
        else
            m_bits >>= count;
        m_count -= count;
    }
    uint32_t take(int count)
    {
        const uint32_t value = peek(count);
        skip(count);
        return value;
    }
    /// How many bits were taken that are not in the data.
    uint64_t missingBits() const { return m_padding > uint64_t(m_count) ? m_padding - uint64_t(m_count) : 0; }

private:
    void fill()
    {
        if (m_end - m_at >= 8)
        {
            uint64_t next;
            std::memcpy(&next, m_at, sizeof(next));
            if constexpr ((ORDER == BitOrder::HighFirst) == (std::endian::native == std::endian::little))
                next = std::byteswap(next);
            const int bytes = (63 - m_count) >> 3;
            next = ORDER == BitOrder::HighFirst ? next >> (64 - bytes * 8) << (64 - bytes * 8) >> m_count :
                next << (64 - bytes * 8) >> (64 - bytes * 8) << m_count;
            m_bits |= next;
            m_at += bytes;
            m_count += bytes * 8;
            return;
        }
        for (; m_count <= 56; m_count += 8)
        {
            uint64_t byte = 0;
            if (m_at < m_end)
                byte = *m_at++;
            else
                m_padding += 8;
            m_bits |= ORDER == BitOrder::HighFirst ? byte << (56 - m_count) : byte << m_count;
        }
    }

    const uint8_t * m_at;
    const uint8_t * m_end;
    uint64_t m_bits = 0;
    uint64_t m_padding = 0; /// zeros that were added behind the end
    int m_count = 0;
};

}
