#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include "file_support.h"

inline void put16(Bytes & out, uint32_t value)
{
    out.push_back(uint8_t(value));
    out.push_back(uint8_t(value >> 8));
}

inline void put32(Bytes & out, uint32_t value)
{
    put16(out, value);
    put16(out, value >> 16);
}

inline void patch32(Bytes & out, size_t at, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out[at + i] = uint8_t(value >> (8 * i));
}

class Directory
{
public:
    Directory & bytes(uint16_t tag, Bytes values, uint16_t type = 1)
    {
        const uint32_t count = uint32_t(values.size());
        return add(tag, type, count, std::move(values));
    }
    Directory & text(uint16_t tag, const std::string & value)
    {
        Bytes data(value.begin(), value.end());
        data.push_back(0);
        return bytes(tag, std::move(data), 2);
    }
    Directory & shorts(uint16_t tag, const std::vector<uint32_t> & values, uint16_t type = 3)
    {
        Bytes data;
        for (uint32_t value : values)
            put16(data, value);
        return add(tag, type, uint32_t(values.size()), std::move(data));
    }
    Directory & longs(uint16_t tag, const std::vector<uint32_t> & values)
    {
        Bytes data;
        for (uint32_t value : values)
            put32(data, value);
        return add(tag, 4, uint32_t(values.size()), std::move(data));
    }
    /// Signed fractions of 10000.
    Directory & fractions(uint16_t tag, const std::vector<double> & values, uint16_t type = 10)
    {
        Bytes data;
        for (double value : values)
        {
            put32(data, uint32_t(int32_t(value * 10000.0 + (value < 0 ? -0.5 : 0.5))));
            put32(data, 10000);
        }
        return add(tag, type, uint32_t(values.size()), std::move(data));
    }
    Directory & floats(uint16_t tag, const std::vector<float> & values)
    {
        Bytes data;
        for (float value : values)
            put32(data, std::bit_cast<uint32_t>(value));
        return add(tag, 11, uint32_t(values.size()), std::move(data));
    }
    Directory & doubles(uint16_t tag, const std::vector<double> & values)
    {
        Bytes data;
        for (double value : values)
        {
            const uint64_t bits = std::bit_cast<uint64_t>(value);
            put32(data, uint32_t(bits));
            put32(data, uint32_t(bits >> 32));
        }
        return add(tag, 12, uint32_t(values.size()), std::move(data));
    }
    Directory & remove(uint16_t tag)
    {
        m_entries.erase(tag);
        return *this;
    }

    /// Appends the directory and its values to a file and returns its position. Positions of values count from base.
    uint32_t appendTo(Bytes & file, uint32_t next = 0, uint32_t base = 0) const
    {
        file.resize((file.size() + 1) & ~size_t(1));
        const size_t start = file.size();
        put16(file, uint32_t(m_entries.size()));
        size_t values_at = start + 2 + m_entries.size() * 12 + 4;
        Bytes values;
        for (const auto & [tag, entry] : m_entries)
        {
            put16(file, tag);
            put16(file, entry.type);
            put32(file, entry.count);
            Bytes data = entry.data;
            if (data.size() <= 4)
            {
                data.resize(4);
                file.insert(file.end(), data.begin(), data.end());
                continue;
            }
            put32(file, uint32_t(values_at + values.size() - base));
            data.resize((data.size() + 1) & ~size_t(1));
            values.insert(values.end(), data.begin(), data.end());
        }
        put32(file, next);
        file.insert(file.end(), values.begin(), values.end());
        return uint32_t(start);
    }
private:
    struct Entry
    {
        uint16_t type;
        uint32_t count;
        Bytes data;
    };

    Directory & add(uint16_t tag, uint16_t type, uint32_t count, Bytes data)
    {
        m_entries[tag] = {type, count, std::move(data)};
        return *this;
    }

    std::map<uint16_t, Entry> m_entries;
};

inline uint32_t append(Bytes & file, std::span<const uint8_t> data)
{
    file.resize((file.size() + 1) & ~size_t(1));
    const size_t start = file.size();
    file.insert(file.end(), data.begin(), data.end());
    return uint32_t(start);
}
