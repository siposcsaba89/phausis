#include "tiff_directory.h"

#include <cmath>
#include <utility>

namespace rawio
{
namespace
{
const size_t MAX_TEXT = 200;
const uint32_t MAX_DENOMINATOR = 1'000'000;

void put16(Bytes & out, uint32_t value)
{
    out.push_back(uint8_t(value));
    out.push_back(uint8_t(value >> 8));
}

void put32(Bytes & out, uint32_t value)
{
    put16(out, value);
    put16(out, value >> 16);
}

/// The simplest fraction that is as good as the value, so that 1/250 s stays 1/250.
std::pair<uint32_t, uint32_t> toFraction(double value)
{
    uint64_t numerator = 1, denominator = 0, previous_numerator = 0, previous_denominator = 1;
    double rest = value;
    for (int i = 0; i < 32; ++i)
    {
        const uint64_t whole = uint64_t(rest);
        const uint64_t next_numerator = whole * numerator + previous_numerator;
        const uint64_t next_denominator = whole * denominator + previous_denominator;
        if (next_denominator > MAX_DENOMINATOR || next_numerator > UINT32_MAX)
            break;
        previous_numerator = std::exchange(numerator, next_numerator);
        previous_denominator = std::exchange(denominator, next_denominator);
        if (std::abs(double(numerator) / double(denominator) - value) <= value * 1e-7 || rest == double(whole))
            break;
        rest = 1.0 / (rest - double(whole));
        if (rest > UINT32_MAX)
            break;
    }
    return {uint32_t(numerator), uint32_t(denominator)};
}
}

Bytes startTiff()
{
    return {'I', 'I', 42, 0, 8, 0, 0, 0};
}

void Directory::text(uint16_t tag, std::string_view value)
{
    if (value.empty())
        return;
    Bytes data;
    for (const char c : value.substr(0, MAX_TEXT))
        data.push_back(c >= ' ' && c <= '~' ? uint8_t(c) : uint8_t('?'));
    data.push_back(0);
    const uint32_t count = uint32_t(data.size());
    m_entries[tag] = {2, count, std::move(data)};
}

void Directory::numbers16(uint16_t tag, std::span<const uint32_t> values)
{
    Bytes data;
    for (const uint32_t value : values)
        put16(data, value);
    m_entries[tag] = {3, uint32_t(values.size()), std::move(data)};
}

void Directory::numbers32(uint16_t tag, std::span<const uint32_t> values)
{
    Bytes data;
    for (const uint32_t value : values)
        put32(data, value);
    m_entries[tag] = {4, uint32_t(values.size()), std::move(data)};
}

void Directory::fraction(uint16_t tag, const std::optional<double> & value)
{
    if (!value || !(*value > 0.0) || *value > UINT32_MAX)
        return;
    const auto [numerator, denominator] = toFraction(*value);
    if (numerator == 0 || denominator == 0)
        return;
    Bytes data;
    put32(data, numerator);
    put32(data, denominator);
    m_entries[tag] = {5, 1, std::move(data)};
}

void Directory::version(uint16_t tag, std::string_view value)
{
    data(tag, Bytes(value.begin(), value.end()));
}

void Directory::data(uint16_t tag, Bytes value)
{
    const uint32_t count = uint32_t(value.size());
    m_entries[tag] = {7, count, std::move(value)};
}

uint32_t Directory::size() const
{
    size_t size = 2 + m_entries.size() * 12 + 4;
    for (const auto & [tag, entry] : m_entries)
        size += sizeOutside(entry);
    return uint32_t(size);
}

void Directory::appendTo(Bytes & out) const
{
    const size_t values_at = out.size() + 2 + m_entries.size() * 12 + 4;
    Bytes values;
    put16(out, uint32_t(m_entries.size()));
    for (const auto & [tag, entry] : m_entries)
    {
        put16(out, tag);
        put16(out, entry.type);
        put32(out, entry.count);
        const bool is_inline = sizeOutside(entry) == 0;
        if (!is_inline)
            put32(out, uint32_t(values_at + values.size()));
        Bytes & target = is_inline ? out : values;
        target.insert(target.end(), entry.data.begin(), entry.data.end());
        target.resize(target.size() + (is_inline ? 4 - entry.data.size() : entry.data.size() % 2));
    }
    put32(out, 0);
    out.insert(out.end(), values.begin(), values.end());
}

size_t Directory::sizeOutside(const Entry & entry)
{
    return entry.data.size() <= 4 ? 0 : (entry.data.size() + 1) & ~size_t(1);
}
}
