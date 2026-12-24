#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rawio
{
using Bytes = std::vector<uint8_t>;

/// The header of a little-endian file whose first directory comes directly behind it.
Bytes startTiff();

class Directory
{
public:
    void text(uint16_t tag, std::string_view value);
    void number16(uint16_t tag, uint32_t value) { numbers16(tag, {&value, 1}); }
    void numbers16(uint16_t tag, std::span<const uint32_t> values);
    void number32(uint16_t tag, uint32_t value) { numbers32(tag, {&value, 1}); }
    void numbers32(uint16_t tag, std::span<const uint32_t> values);
    /// A value that is no positive number is left out.
    void fraction(uint16_t tag, const std::optional<double> & value);
    void version(uint16_t tag, std::string_view value);
    void data(uint16_t tag, Bytes value);

    uint32_t size() const;
    /// The offsets count from the start of out.
    void appendTo(Bytes & out) const;
private:
    struct Entry
    {
        uint16_t type;
        uint32_t count;
        Bytes data;
    };

    static size_t sizeOutside(const Entry & entry);

    std::map<uint16_t, Entry> m_entries;
};
}
