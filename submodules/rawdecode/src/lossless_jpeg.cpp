#include "lossless_jpeg.h"
#include "reader.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
int u16be(const uint8_t * p)
{
    return p[0] << 8 | p[1];
}

[[noreturn]] void corrupt(const char * what)
{
    throw Error(Status::Corrupt, what);
}

int predict(int predictor, int left, int up, int up_left)
{
    switch (predictor)
    {
    case 1: return left;
    case 2: return up;
    case 3: return up_left;
    case 4: return left + up - up_left;
    case 5: return left + ((up - up_left) >> 1);
    case 6: return up + ((left - up_left) >> 1);
    default: return (left + up) >> 1;
    }
}
}

class LosslessJpeg::BitReader
{
public:
    BitReader(const uint8_t * begin, const uint8_t * end) : m_p(begin), m_end(end) {}

    uint32_t peek16()
    {
        fill();
        return uint32_t(m_acc >> (m_count - 16)) & 0xFFFF;
    }
    void skip(int n) { m_count -= n; }
    uint32_t take(int n)
    {
        fill();
        m_count -= n;
        return uint32_t(m_acc >> m_count) & ((1u << n) - 1u);
    }
    bool overrun() const { return m_count < m_padding; }

    void restart()
    {
        m_acc = 0;
        m_count = m_padding = 0;
        while (m_p + 1 < m_end && !(m_p[0] == 0xFF && m_p[1] >= 0xD0 && m_p[1] <= 0xD7))
            ++m_p;
        if (m_p + 1 >= m_end)
            corrupt("missing JPEG restart marker");
        m_p += 2;
    }

private:
    void fill()
    {
        if (m_count >= 16)
            return;
        while (m_count <= 48)
        {
            uint32_t b = 0;
            if (m_p < m_end && *m_p != 0xFF)
                b = *m_p++;
            else if (m_p + 1 < m_end && m_p[1] == 0)
            {
                b = 0xFF;
                m_p += 2;
            }
            else
                m_padding += 8;
            m_acc = m_acc << 8 | b;
            m_count += 8;
        }
    }

    const uint8_t * m_p;
    const uint8_t * m_end;
    uint64_t m_acc = 0;
    int m_count = 0;
    int m_padding = 0;
};

LosslessJpeg::LosslessJpeg(const uint8_t * data, size_t size) : m_end(data + size)
{
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8)
        corrupt("not a JPEG stream");
    const uint8_t * p = data + 2;
    while (!m_scan)
    {
        if (m_end - p < 4 || p[0] != 0xFF)
            corrupt("invalid JPEG header");
        const uint8_t marker = p[1];
        const size_t length = size_t(u16be(p + 2));
        if (length < 2 || size_t(m_end - p) < 2 + length)
            corrupt("invalid JPEG header");
        const uint8_t * body = p + 4;
        const size_t body_size = length - 2;
        if (marker == 0xC3)
            readFrame(body, body_size);
        else if (marker == 0xC4)
            readTables(body, body_size);
        else if (marker == 0xDD && body_size >= 2)
            m_restart_interval = u16be(body);
        else if (marker == 0xDA)
        {
            readScan(body, body_size);
            m_scan = body + body_size;
        }
        else if (marker >= 0xC0 && marker <= 0xCF)
            throw Error(Status::Unsupported, "not a lossless Huffman JPEG");
        p += 2 + length;
    }
}

void LosslessJpeg::readFrame(const uint8_t * p, size_t size)
{
    if (size < 6 || m_components)
        corrupt("invalid JPEG frame header");
    m_precision = p[0];
    m_height = u16be(p + 1);
    m_width = u16be(p + 3);
    const int components = p[5];
    if (components < 1 || components > 4 || size < 6 + size_t(components) * 3 ||
        m_precision < 8 || m_precision > 16 || !m_width || !m_height)
        corrupt("invalid JPEG frame header");
    for (int c = 0; c < components; ++c)
    {
        m_component_ids[c] = p[6 + c * 3];
        if (p[7 + c * 3] != 0x11)
            throw Error(Status::Unsupported, "reduced-size raw with subsampled colour is not supported");
    }
    m_components = components;
}

void LosslessJpeg::readTables(const uint8_t * p, size_t size)
{
    const uint8_t * end = p + size;
    while (p < end)
    {
        if (end - p < 17 || (p[0] & 0x0F) > 3 || p[0] >> 4)
            corrupt("invalid JPEG Huffman table");
        HuffmanTable & t = m_tables[p[0] & 3];
        const uint8_t * counts = p + 1;
        p += 17;
        size_t total = 0;
        for (int i = 0; i < 16; ++i)
            total += counts[i];
        if (total == 0 || total > sizeof(t.symbols) || size_t(end - p) < total)
            corrupt("invalid JPEG Huffman table");
        std::memcpy(t.symbols, p, total);
        p += total;
        std::memset(t.lookup_length, 0, sizeof(t.lookup_length));
        uint32_t code = 0;
        int32_t index = 0;
        t.limit[0] = 0;
        for (int length = 1; length <= 16; ++length)
        {
            t.symbol_offset[length] = index - int32_t(code);
            for (int i = 0; i < counts[length - 1]; ++i, ++code, ++index)
            {
                if (code >= 1u << length || t.symbols[index] > 16)
                    corrupt("invalid JPEG Huffman table");
                if (length <= HuffmanTable::LOOKUP_BITS)
                {
                    const int shift = HuffmanTable::LOOKUP_BITS - length;
                    std::fill_n(t.lookup_length + (code << shift), size_t(1) << shift, uint8_t(length));
                    std::fill_n(t.lookup_symbol + (code << shift), size_t(1) << shift, t.symbols[index]);
                }
            }
            t.limit[length] = code << (16 - length);
            code <<= 1;
        }
        t.defined = true;
    }
}

void LosslessJpeg::readScan(const uint8_t * p, size_t size)
{
    if (!m_components || size < 1 || p[0] != m_components || size < 4 + size_t(m_components) * 2)
        throw Error(Status::Unsupported, "unsupported JPEG scan layout");
    for (int c = 0; c < m_components; ++c)
    {
        const int table = p[2 + c * 2] >> 4;
        if (p[1 + c * 2] != m_component_ids[c] || table > 3 || !m_tables[table].defined)
            corrupt("invalid JPEG scan header");
        m_table_index[c] = table;
    }
    const uint8_t * tail = p + 1 + m_components * 2;
    m_predictor = tail[0];
    if (m_predictor < 1 || m_predictor > 7 || tail[2] & 0x0F)
        throw Error(Status::Unsupported, "unsupported JPEG predictor");
    if (m_restart_interval % m_width)
        throw Error(Status::Unsupported, "unsupported JPEG restart interval");
}

int LosslessJpeg::decodeDifference(BitReader & in, const HuffmanTable & table)
{
    const uint32_t bits = in.peek16();
    const uint32_t head = bits >> (16 - HuffmanTable::LOOKUP_BITS);
    int length = table.lookup_length[head];
    int category;
    if (length)
        category = table.lookup_symbol[head];
    else
    {
        length = HuffmanTable::LOOKUP_BITS + 1;
        while (length <= 16 && bits >= table.limit[length])
            ++length;
        if (length > 16)
            corrupt("invalid JPEG code");
        category = table.symbols[int32_t(bits >> (16 - length)) + table.symbol_offset[length]];
    }
    in.skip(length);
    if (category == 0)
        return 0;
    if (category == 16)
        return 32768;
    const int value = int(in.take(category));
    return value >> (category - 1) ? value : value - (1 << category) + 1;
}

void LosslessJpeg::decode(const std::function<void(int, const uint16_t *)> & sink) const
{
    const int n = m_components;
    const int count = m_width * n;
    std::vector<uint16_t> current(static_cast<size_t>(count)), previous(static_cast<size_t>(count));
    BitReader in(m_scan, m_end);
    const int rows_per_interval = m_restart_interval / m_width;
    const int initial = 1 << (m_precision - 1);
    const int max = (1 << m_precision) - 1;
    for (int y = 0; y < m_height; ++y)
    {
        const bool restarted = rows_per_interval && y && y % rows_per_interval == 0;
        if (restarted)
            in.restart();
        const bool first_row = y == 0 || restarted;
        for (int x = 0; x < count; ++x)
        {
            const int left = x - n;
            int prediction;
            if (left < 0)
                prediction = first_row ? initial : previous[x];
            else if (first_row)
                prediction = current[left];
            else
                prediction = predict(m_predictor, current[left], previous[x], previous[left]);
            const int value = (prediction + decodeDifference(in, m_tables[m_table_index[x % n]])) & 0xFFFF;
            if (value > max)
                corrupt("invalid JPEG data");
            current[x] = uint16_t(value);
        }
        if (in.overrun())
            corrupt("truncated JPEG data");
        sink(y, current.data());
        current.swap(previous);
    }
}

}
