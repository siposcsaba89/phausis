#include "formats.h"
#include "picture_settings.h"
#include "unpack.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
const uint64_t MIN_BITS_PER_PIXEL = 2;
const uint64_t MOST_MISSING_BITS = 64;
const double KELVIN_ZERO = 53190.0; /// the table of white balances stores the difference to it
const uint16_t KELVIN_TABLE = 0x0221;

enum class Packing
{
    Words,
    Bits,
    Differences
};

/// From a code to the number of bits of a difference.
class CodeTable
{
public:
    static constexpr int MOST_BITS = 12;

    CodeTable() = default;
    CodeTable(const std::vector<uint8_t> & data, ByteOrder order)
    {
        const size_t header = 14;
        const size_t count = (u16(data.data(), order) + 12) & 15;
        if (data.size() < header + count * 3)
            throw Error(Status::Corrupt, "invalid code table of a PEF");
        for (size_t i = 0; i < count; ++i)
        {
            const size_t code = u16(&data[header + i * 2], order);
            const int length = data[header + count * 2 + i];
            if (length < 1 || length > MOST_BITS)
                throw Error(Status::Corrupt, "invalid code table of a PEF");
            const size_t size = m_entries.size() >> length;
            if (code % size != 0 || code >= m_entries.size())
                throw Error(Status::Corrupt, "invalid code table of a PEF");
            std::fill_n(m_entries.begin() + ptrdiff_t(code), size, Entry{uint8_t(length), uint8_t(i)});
        }
    }

    /// As in a lossless JPEG: the difference is negative when its first bit is 0.
    int takeDifference(BitReader<BitOrder::HighFirst> & in) const
    {
        const Entry entry = m_entries[in.peek(MOST_BITS)];
        if (!entry.length)
            throw Error(Status::Corrupt, "invalid PEF bit stream");
        in.skip(entry.length);
        if (!entry.bits)
            return 0;
        const int value = int(in.take(entry.bits));
        return value >> (entry.bits - 1) ? value : value - (1 << entry.bits) + 1;
    }

private:
    struct Entry
    {
        uint8_t length = 0; /// of the code. 0: there is no such code
        uint8_t bits = 0;
    };
    std::array<Entry, 1 << MOST_BITS> m_entries{};
};

class Pef : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    int bits = 0;
    Packing packing = Packing::Words;
    uint64_t offset = 0;
    uint64_t size = 0;
    CodeTable codes;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        const std::vector<uint8_t> data = reader.read(offset, size);
        const std::span<uint16_t> out(mosaic, size_t(width) * size_t(height));
        switch (packing)
        {
        case Packing::Words: return unpackWords(data.data(), ByteOrder::Big, out);
        case Packing::Bits: return unpackBits<BitOrder::HighFirst>(data, bits, out);
        case Packing::Differences: return addDifferences(data, mosaic);
        }
    }

private:
    /// Each is to the last pixel of the same colour in the row, at the start of a row to the one two rows above.
    void addDifferences(std::span<const uint8_t> data, uint16_t * mosaic) const
    {
        BitReader<BitOrder::HighFirst> in(data);
        int start[2][2] = {};
        for (int32_t y = 0; y < height; ++y)
        {
            uint16_t * row = mosaic + size_t(y) * size_t(width);
            int last[2] = {start[y & 1][0], start[y & 1][1]};
            for (int32_t x = 0; x < width; ++x)
            {
                int & value = last[x & 1];
                value += codes.takeDifference(in);
                if (value < 0 || value >> bits != 0)
                    throw Error(Status::Corrupt, "invalid PEF bit stream");
                row[x] = uint16_t(value);
                if (x < 2)
                    start[y & 1][x] = value;
            }
            if (in.missingBits() > MOST_MISSING_BITS)
                throw Error(Status::Corrupt, "truncated PEF bit stream");
        }
    }
};

std::optional<Ifd> openNotes(Reader & reader, const Ifd & exif)
{
    if (!exif.has(0x927C))
        return std::nullopt;
    const uint64_t offset = exif.dataOffset(0x927C);
    const std::vector<uint8_t> start = reader.read(offset, 10);
    const auto orderAt = [&](size_t i) { return start[i] == 'I' ? ByteOrder::Little : ByteOrder::Big; };
    if (std::memcmp(start.data(), "AOC\0", 4) == 0)
        return Ifd(reader, offset + 6, 0, start[4] == 'I' ? ByteOrder::Little : exif.byteOrder());
    if (std::memcmp(start.data(), "PENTAX \0", 8) == 0)
        return Ifd(reader, offset + 10, int64_t(offset), orderAt(8));
    return std::nullopt;
}

struct SensorArea
{
    int32_t width, height;
    Rect picture;
};
/// Of cameras that do not store it. As in the DNG files that they write.
const SensorArea SENSOR_AREAS[] = {
    {4960, 3300, {12, 24, 4928, 3264}}, /// K-01, K-30, K-50, K-500
    {5504, 3664, {10, 4, 5472, 3648}}, /// K-S1, K-S2
    {6080, 4032, {16, 16, 6016, 4000}}, /// K-3, K-3 II
    {6080, 4064, {66, 32, 6000, 4000}}, /// K-70, KF
    {6112, 4060, {60, 44, 6016, 4000}}, /// KP
    {6304, 4224, {54, 58, 6192, 4128}}, /// K-3 Mark III
    {7392, 4950, {14, 28, 7360, 4912}}, /// K-1, K-1 Mark II
    {8384, 6208, {58, 8, 8256, 6192}}, /// 645Z
};

Rect pictureArea(const Info & info, const Ifd & notes)
{
    if (notes.has(0x0038) && notes.has(0x0039))
    {
        const std::vector<int64_t> origin = notes.values(0x0038, 2), size = notes.values(0x0039, 2);
        return {int32_t(origin[0]), int32_t(origin[1]), int32_t(size[0]), int32_t(size[1])};
    }
    for (const SensorArea & area : SENSOR_AREAS)
        if (area.width == info.width && area.height == info.height)
            return area.picture;
    const auto largest = std::ranges::max_element(info.previews, {}, &Preview::width);
    if (largest == info.previews.end() || largest->width > info.width || largest->height > info.height ||
        largest->width < info.width / 2)
        return {0, 0, info.width, info.height};
    return {(info.width - largest->width) / 4 * 2, (info.height - largest->height) / 4 * 2, largest->width, largest->height};
}

void readPresets(Info & info, const Ifd & notes)
{
    const double unity = 8192.0;
    if (notes.has(KELVIN_TABLE))
    {
        const std::vector<uint8_t> data = notes.bytes(KELVIN_TABLE, 2);
        const size_t record = 8;
        const size_t count = std::min<size_t>(u16(data.data(), notes.byteOrder()), (data.size() - 2) / record);
        for (size_t i = 0; i < count; ++i)
        {
            const uint8_t * p = &data[2 + i * record];
            const float temperature = float(KELVIN_ZERO - u16(p, notes.byteOrder()));
            if (temperature >= 2000.0f && temperature <= 12000.0f)
                addPreset(info, temperature, u16(p + 4, notes.byteOrder()), unity, u16(p + 6, notes.byteOrder()));
        }
        return;
    }
    const std::pair<uint16_t, float> presets[] = {{0x0210, 2850.0f}, {0x020D, 5200.0f}, {0x020F, 6000.0f}, {0x020E, 8000.0f}};
    for (const auto & [tag, temperature] : presets)
        if (notes.has(tag))
        {
            const std::vector<int64_t> v = notes.values(tag, 4);
            addPreset(info, temperature, double(v[0]), (v[1] + v[2]) / 2.0, double(v[3]));
        }
}

std::string toneName(int64_t tone)
{
    const std::string_view names[] = {"Natural", "Bright", "Portrait", "Landscape", "Vibrant", "Monochrome", "Muted",
        "Reversal Film", "Bleach Bypass", "Radiant", "Cross Processing", "Flat"};
    return tone >= 0 && size_t(tone) < std::size(names) ? std::string(names[tone]) : std::string();
}

void readPreviews(Reader & reader, const Ifd & ifd0, Info & info)
{
    const int most_directories = 4;
    uint64_t next = ifd0.next();
    for (int i = 0; next && i < most_directories; ++i)
    {
        const Ifd directory(reader, next, 0, ifd0.byteOrder());
        if (directory.has(0x0201) && directory.has(0x0202))
            addPreview(info, reader, uint64_t(directory.value(0x0201)), uint64_t(directory.value(0x0202)));
        next = directory.next();
    }
}

void readStrip(const Ifd & ifd0, Pef & pef, uint64_t file_size)
{
    pef.offset = uint64_t(ifd0.value(0x0111));
    pef.size = uint64_t(ifd0.value(0x0117));
    const uint64_t pixels = uint64_t(pef.width) * uint64_t(pef.height);
    uint64_t least_bits = 0;
    switch (const int64_t compression = ifd0.value(0x0103))
    {
    case 1: pef.packing = Packing::Words; least_bits = pixels * 16; break;
    case 32773: pef.packing = Packing::Bits; least_bits = pixels * uint64_t(pef.bits); break;
    case 65535: pef.packing = Packing::Differences; least_bits = pixels * MIN_BITS_PER_PIXEL; break;
    default: throw Error(Status::Unsupported, "unknown compression " + std::to_string(compression) + " of a PEF");
    }
    if (ifd0.values(0x0111).size() != 1)
        throw Error(Status::Unsupported, "a PEF in several parts");
    if (pef.offset > file_size || pef.size > file_size - pef.offset || pef.size * 8 < least_bits)
        throw Error(Status::Corrupt, "truncated file");
}
}

std::unique_ptr<Format> openPef(Reader & reader, Info & info)
{
    const std::vector<uint8_t> magic = reader.read(0, 4);
    if (std::memcmp(magic.data(), "MM\0*", 4) != 0 && std::memcmp(magic.data(), "II*\0", 4) != 0)
        return nullptr;
    const Ifd ifd0 = Ifd::atHeader(reader, 0);
    const std::string make = optionalTag([&]() { return ifd0.text(0x010F); });
    const uint16_t dng_version = 0xC612;
    if ((!make.starts_with("PENTAX") && !make.starts_with("RICOH") && !make.starts_with("SAMSUNG TECHWIN")) ||
        ifd0.has(dng_version) || !ifd0.has(0x0111) || !ifd0.has(0x8769))
        return nullptr;
    const Ifd exif(reader, uint64_t(ifd0.value(0x8769)), 0, ifd0.byteOrder());
    const std::optional<Ifd> notes = openNotes(reader, exif);
    if (!notes)
        return nullptr;
    info.make = make;
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    auto pef = std::make_unique<Pef>();
    const auto side = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(ifd0.value(tag), 0, 1 << 20)); };
    pef->width = info.width = side(0x0100);
    pef->height = info.height = side(0x0101);
    pef->bits = int(ifd0.value(0x0102));
    if (pef->bits != 12 && pef->bits != 14)
        throw Error(Status::Unsupported, "PEF with " + std::to_string(pef->bits) + " bits");
    info.white = float((1 << pef->bits) - 1);
    info.crop = {0, 0, info.width, info.height};

    if (!readBayerPattern(info, exif))
        throw Error(Status::Unsupported, "the sensor of the " + info.model + " has no colour filters");
    checkGeometry(info);
    readStrip(ifd0, *pef, reader.size());
    if (pef->packing == Packing::Differences)
        pef->codes = CodeTable(notes->bytes(0x0220, 14), notes->byteOrder());

    const std::vector<int64_t> black = notes->values(0x0200, 4);
    std::ranges::transform(std::span(black).first(4), info.black.begin(), [](int64_t v) { return float(v); });
    const std::vector<int64_t> balance = notes->values(0x0201, 4);
    setWhiteBalance(info, double(balance[0]), (balance[1] + balance[2]) / 2.0, double(balance[3]));
    readPresets(info, *notes);
    setListedMatrix(info);
    info.xyz_to_camera.reset();
    readPreviews(reader, ifd0, info);
    info.crop = pictureArea(info, *notes);
    checkGeometry(info);

    readCapture(info, exif);
    info.picture_style = optionalTag([&]() { return toneName(notes->value(0x004F)); });
    const uint16_t highlight_correction = 0x0069, shadow_correction = 0x0079;
    info.tone_adjusted = anyOf({isChanged(*notes, highlight_correction), isChanged(*notes, shadow_correction)});
    info.preview_colour_space = colourSpace(*notes, 0x0037, 0);
    return pef;
}

}
