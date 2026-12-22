#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace rawdecode
{

/// Lossless Huffman JPEG (ITU-T T.81, SOF3) with 1 to 4 interleaved components.
class LosslessJpeg
{
public:
    /// The data must outlive this object.
    LosslessJpeg(const uint8_t * data, size_t size);

    int width() const { return m_width; }
    int height() const { return m_height; }
    int components() const { return m_components; }
    int precision() const { return m_precision; }

    /// Calls sink(row, samples) from top to bottom with width() * components() interleaved samples.
    void decode(const std::function<void(int, const uint16_t *)> & sink) const;

private:
    struct HuffmanTable
    {
        static const int LOOKUP_BITS = 9;
        bool defined = false;
        uint8_t lookup_length[1 << LOOKUP_BITS];
        uint8_t lookup_symbol[1 << LOOKUP_BITS];
        uint32_t limit[18]; /// first left-aligned 16-bit code that is longer than the index
        int32_t symbol_offset[17];
        uint8_t symbols[256];
    };
    class BitReader;

    void readFrame(const uint8_t * p, size_t size);
    void readTables(const uint8_t * p, size_t size);
    void readScan(const uint8_t * p, size_t size);
    static int decodeDifference(BitReader & in, const HuffmanTable & table);

    const uint8_t * m_scan = nullptr;
    const uint8_t * m_end = nullptr;
    int m_width = 0;
    int m_height = 0;
    int m_components = 0;
    int m_precision = 0;
    int m_predictor = 0;
    int m_restart_interval = 0;
    uint8_t m_component_ids[4];
    int m_table_index[4];
    HuffmanTable m_tables[4];
};

}
