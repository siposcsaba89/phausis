#include "icc_profile.h"

#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace rawio
{
namespace
{
const size_t HEADER_SIZE = 128;
const int CURVE_POINTS = 1024;

using Xyz = std::array<uint32_t, 3>; /// fixed point, 65536 = 1

/// The primaries of sRGB, adapted from D65 to D50 with the Bradford method. They add up to exactly D50.
const Xyz RED{0x6FA0, 0x38F5, 0x0390};
const Xyz GREEN{0x6297, 0xB787, 0x18D9};
const Xyz BLUE{0x249F, 0x0F84, 0xB6C4};
const Xyz D50{0xF6D6, 0x10000, 0xD32D};

class BigEndian
{
public:
    void put16(uint32_t value)
    {
        data.push_back(uint8_t(value >> 8));
        data.push_back(uint8_t(value));
    }
    void put32(uint32_t value)
    {
        put16(value >> 16);
        put16(value);
    }
    void put(std::string_view text) { data.insert(data.end(), text.begin(), text.end()); }
    void put(const Xyz & colour)
    {
        for (uint32_t value : colour)
            put32(value);
    }
    void fill(size_t size) { data.resize(size); }

    std::vector<uint8_t> data;
};

std::vector<uint8_t> description(std::string_view text)
{
    const size_t unused_unicode_and_script_parts = 4 + 4 + 2 + 1 + 67;
    BigEndian out;
    out.put("desc");
    out.put32(0);
    out.put32(uint32_t(text.size() + 1));
    out.put(text);
    out.fill(out.data.size() + 1 + unused_unicode_and_script_parts);
    return out.data;
}

std::vector<uint8_t> plainText(std::string_view text)
{
    BigEndian out;
    out.put("text");
    out.put32(0);
    out.put(text);
    out.fill(out.data.size() + 1);
    return out.data;
}

std::vector<uint8_t> colour(const Xyz & value)
{
    BigEndian out;
    out.put("XYZ ");
    out.put32(0);
    out.put(value);
    return out.data;
}

std::vector<uint8_t> curve()
{
    BigEndian out;
    out.put("curv");
    out.put32(0);
    out.put32(CURVE_POINTS);
    for (int i = 0; i < CURVE_POINTS; ++i)
    {
        const double v = double(i) / (CURVE_POINTS - 1);
        const double linear = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        out.put16(uint32_t(std::lround(linear * 65535.0)));
    }
    return out.data;
}
}

std::vector<uint8_t> srgbProfile()
{
    const std::pair<std::vector<std::string_view>, std::vector<uint8_t>> parts[] = {
        {{"desc"}, description("sRGB")},
        {{"cprt"}, plainText("No copyright, use freely")},
        {{"wtpt"}, colour(D50)},
        {{"rXYZ"}, colour(RED)},
        {{"gXYZ"}, colour(GREEN)},
        {{"bXYZ"}, colour(BLUE)},
        {{"rTRC", "gTRC", "bTRC"}, curve()},
    };
    uint32_t tag_count = 0;
    for (const auto & [names, data] : parts)
        tag_count += uint32_t(names.size());

    BigEndian tags, values;
    const size_t values_at = HEADER_SIZE + 4 + size_t(tag_count) * 12;
    tags.put32(tag_count);
    for (const auto & [names, data] : parts)
    {
        for (std::string_view name : names)
        {
            tags.put(name);
            tags.put32(uint32_t(values_at + values.data.size()));
            tags.put32(uint32_t(data.size()));
        }
        values.data.insert(values.data.end(), data.begin(), data.end());
        values.fill((values.data.size() + 3) & ~size_t(3));
    }

    BigEndian profile;
    profile.put32(uint32_t(values_at + values.data.size()));
    profile.put32(0);
    profile.put32(0x02100000);
    profile.put("mntrRGB XYZ ");
    for (uint32_t part_of_date : {2026, 1, 1, 0, 0, 0})
        profile.put16(part_of_date);
    profile.put("acsp");
    profile.fill(68);
    profile.put(D50);
    profile.fill(HEADER_SIZE);
    profile.data.insert(profile.data.end(), tags.data.begin(), tags.data.end());
    profile.data.insert(profile.data.end(), values.data.begin(), values.data.end());
    return profile.data;
}
}
