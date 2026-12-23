#include "exif.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace rawio
{
namespace
{
const char SOFTWARE[] = "PixelLight";
const size_t MAX_TEXT = 200;
const uint32_t MAX_DENOMINATOR = 1'000'000;
const uint32_t MAX_SHORT = 0xFFFF;
const uint32_t TIFF_HEADER_SIZE = 8;
const uint16_t EXIF_POINTER = 0x8769;

using Bytes = std::vector<uint8_t>;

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

class Directory
{
public:
    void text(uint16_t tag, std::string_view value)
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
    void number16(uint16_t tag, uint32_t value)
    {
        Bytes data;
        put16(data, value);
        m_entries[tag] = {3, 1, std::move(data)};
    }
    void number32(uint16_t tag, uint32_t value)
    {
        Bytes data;
        put32(data, value);
        m_entries[tag] = {4, 1, std::move(data)};
    }
    void fraction(uint16_t tag, const std::optional<double> & value)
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
    void version(uint16_t tag, std::string_view value)
    {
        m_entries[tag] = {7, uint32_t(value.size()), Bytes(value.begin(), value.end())};
    }

    uint32_t size() const
    {
        size_t size = 2 + m_entries.size() * 12 + 4;
        for (const auto & [tag, entry] : m_entries)
            size += sizeOutside(entry);
        return uint32_t(size);
    }

    void appendTo(Bytes & out) const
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
private:
    struct Entry
    {
        uint16_t type;
        uint32_t count;
        Bytes data;
    };

    static size_t sizeOutside(const Entry & entry)
    {
        return entry.data.size() <= 4 ? 0 : (entry.data.size() + 1) & ~size_t(1);
    }

    std::map<uint16_t, Entry> m_entries;
};

void addTime(Directory & exif, const model::CaptureTime & time)
{
    const auto day = std::chrono::floor<std::chrono::days>(time.local);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss clock(time.local - day);
    exif.text(0x9003, std::format("{:04}:{:02}:{:02} {:02}:{:02}:{:02}", int(date.year()), unsigned(date.month()),
        unsigned(date.day()), clock.hours().count(), clock.minutes().count(), clock.seconds().count()));
    if (time.utc_offset)
    {
        const int minutes = int(time.utc_offset->count());
        exif.text(0x9011, std::format("{}{:02}:{:02}", minutes < 0 ? '-' : '+', std::abs(minutes) / 60,
            std::abs(minutes) % 60));
    }
}

void addIso(Directory & exif, uint32_t iso)
{
    const uint16_t recommended_exposure_index = 2;
    exif.number16(0x8827, std::min(iso, MAX_SHORT));
    if (iso < MAX_SHORT)
        return;
    exif.number16(0x8830, recommended_exposure_index);
    exif.number32(0x8832, iso);
}

Bytes makeTiff(const model::Metadata & metadata, model::Size size, bool is_srgb)
{
    Directory exif;
    exif.version(0x9000, "0232");
    exif.number32(0xA002, uint32_t(size.width));
    exif.number32(0xA003, uint32_t(size.height));
    if (is_srgb)
        exif.number16(0xA001, 1);
    if (metadata.capture_time)
        addTime(exif, *metadata.capture_time);
    if (metadata.iso && *metadata.iso > 0)
        addIso(exif, uint32_t(*metadata.iso));
    exif.fraction(0x829A, metadata.shutter_seconds);
    exif.fraction(0x829D, metadata.aperture);
    exif.fraction(0x920A, metadata.focal_length);
    exif.text(0xA434, metadata.lens);

    Directory root;
    root.text(0x010F, metadata.make);
    root.text(0x0110, metadata.model);
    root.number16(0x0112, 1);
    root.text(0x0131, SOFTWARE);
    root.number32(EXIF_POINTER, 0);
    root.number32(EXIF_POINTER, TIFF_HEADER_SIZE + root.size());

    Bytes tiff = {'I', 'I', 42, 0};
    put32(tiff, TIFF_HEADER_SIZE);
    root.appendTo(tiff);
    exif.appendTo(tiff);
    return tiff;
}
}

void insertExif(std::vector<std::byte> & jpeg, const model::Metadata & metadata, model::Size size, bool is_srgb)
{
    const Bytes tiff = makeTiff(metadata, size, is_srgb);
    const size_t length = 2 + 6 + tiff.size();
    Bytes segment = {0xFF, 0xE1, uint8_t(length >> 8), uint8_t(length), 'E', 'x', 'i', 'f', 0, 0};
    segment.insert(segment.end(), tiff.begin(), tiff.end());

    size_t at = 2;
    const auto byte = [&](size_t i) { return std::to_integer<size_t>(jpeg[i]); };
    if (jpeg.size() > 6 && byte(2) == 0xFF && byte(3) == 0xE0)
        at = std::min(jpeg.size(), 4 + (byte(4) << 8 | byte(5)));
    const std::byte * begin = reinterpret_cast<const std::byte *>(segment.data());
    jpeg.insert(jpeg.begin() + ptrdiff_t(at), begin, begin + segment.size());
}
}
