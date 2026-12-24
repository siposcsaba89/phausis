#include "bits.h"
#include "formats.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace rawdecode
{

namespace
{
const size_t STREAM_HEADER = 7;
const uint64_t MIN_BITS_PER_PIXEL = 6;
const uint64_t MOST_MISSING_BITS = 64;
const int MOST_ZEROS = 12;
const int MAX_12BIT = 4095;

struct Context
{
    int magnitude = 0;
    int trend = 0;
    int calm = 0;
};

int predict(const uint16_t * row, const uint16_t * up, int x)
{
    if (!up)
        return x >= 2 ? row[x - 2] : 0;
    if (x < 2)
        return up[x];
    const int west = row[x - 2], north = up[x], north_west = up[x - 2];
    const int dw = std::abs(west - north_west), dn = std::abs(north - north_west);
    const int between = std::max(dw, dn) > 32 ? west + north - north_west : (west + north) >> 1;
    const int nearest = dw > dn ? west : north;
    const bool is_between = std::min(west, north) < north_west && north_west < std::max(west, north);
    return is_between ? between : nearest;
}

class Orf : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    uint64_t offset = 0;
    uint64_t size = 0;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        const std::vector<uint8_t> data = reader.read(offset, size);
        BitReader<BitOrder::HighFirst> in(std::span(data).subspan(STREAM_HEADER));
        const auto is_truncated = [&] { return in.missingBits() > MOST_MISSING_BITS; };
        for (int32_t y = 0; y < height; ++y)
        {
            Context contexts[2];
            uint16_t * row = mosaic + size_t(y) * size_t(width);
            const uint16_t * up = y >= 2 ? row - 2 * ptrdiff_t(width) : nullptr;
            for (int32_t x = 0; x < width; ++x)
            {
                Context & c = contexts[x & 1];
                const int extra = c.calm < 3 ? 2 : 0;
                const int n = std::max(2 + extra, int(std::bit_width(unsigned(c.magnitude))) - extra);
                if (n > 16)
                    throw Error(Status::Corrupt, "invalid ORF bit stream");

                /// The sign, the two lowest bits of the value, zeros up to a one, and the magnitude. Never more than 31 bits.
                const uint32_t code = in.peek(32);
                const bool negative = code >> 31 != 0;
                const int low = int(code >> 29 & 3);
                int high = std::min(std::countl_zero(code << 3), MOST_ZEROS);
                int used = 3 + std::min(high + 1, MOST_ZEROS);
                if (high == MOST_ZEROS)
                {
                    high = int(uint64_t(code << used) >> (16 + n) >> 1);
                    used += 16 - n;
                }
                c.magnitude = high << n | int(code << used >> (32 - n));
                in.skip(used + n);
                const int diff = (negative ? ~c.magnitude : c.magnitude) + c.trend;
                c.trend = (diff * 3 + c.trend) >> 5;
                c.calm = c.magnitude > 16 ? 0 : c.calm + 1;

                const int value = predict(row, up, x) + (diff * 4 | low);
                if (value < 0 || value > MAX_12BIT)
                    throw Error(Status::Corrupt, is_truncated() ? "truncated ORF bit stream" : "invalid ORF bit stream");
                row[x] = uint16_t(value);
            }
            if (is_truncated())
                throw Error(Status::Corrupt, "truncated ORF bit stream");
        }
    }
};

struct PresetTag
{
    uint16_t tag;
    float temperature;
};
const PresetTag PRESETS[] = {{0x0102, 3000.f}, {0x0103, 3300.f}, {0x0104, 3600.f}, {0x0105, 3900.f}, {0x0107, 4300.f},
                             {0x0109, 4800.f}, {0x010A, 5300.f}, {0x010B, 6000.f}, {0x010D, 7500.f}};

std::string modeName(int64_t mode)
{
    switch (mode)
    {
    case 1: return "Vivid";
    case 2: return "Natural";
    case 3: return "Muted";
    case 4: return "Portrait";
    case 5: return "i-Enhance";
    default: return {};
    }
}

uint64_t makerHeaderSize(Reader & reader, uint64_t maker)
{
    const std::vector<uint8_t> id = reader.read(maker, 16);
    if (std::memcmp(id.data(), "OM SYSTEM", 9) == 0)
        return 16;
    if (std::memcmp(id.data(), "OLYMPUS", 7) == 0)
        return 12;
    throw Error(Status::Unsupported, "unknown maker note layout");
}
}

std::unique_ptr<Format> openOrf(Reader & reader, Info & info)
{
    const std::vector<uint8_t> magic = reader.read(0, 8);
    if (std::memcmp(magic.data(), "IIRO", 4) != 0 && std::memcmp(magic.data(), "IIRS", 4) != 0)
        return nullptr;
    const Ifd ifd0(reader, u32(&magic[4]));
    info.make = ifd0.text(0x010F);
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    std::unique_ptr<Orf> orf(new Orf());
    const int64_t width = ifd0.value(0x0100), height = ifd0.value(0x0101);
    if (width > 1 << 16 || height > 1 << 16)
        throw Error(Status::Corrupt, "invalid image size");
    orf->width = info.width = int32_t(width);
    orf->height = info.height = int32_t(height);
    orf->offset = uint64_t(ifd0.value(0x0111));
    orf->size = uint64_t(ifd0.value(0x0117));
    const uint64_t pixels = uint64_t(width) * uint64_t(height);
    if (ifd0.values(0x0111).size() != 1 || orf->size * 8 >= pixels * 12)
        throw Error(Status::Unsupported, "only 12-bit compressed ORF is supported");
    if (orf->offset > reader.size() || orf->size > reader.size() - orf->offset ||
        orf->size <= STREAM_HEADER || orf->size * 8 < pixels * MIN_BITS_PER_PIXEL)
        throw Error(Status::Corrupt, "truncated file");

    const Ifd exif(reader, uint64_t(ifd0.value(0x8769)));
    const uint64_t maker = exif.dataOffset(0x927C);
    const Ifd notes(reader, maker + makerHeaderSize(reader, maker), int64_t(maker));
    const Ifd proc(reader, maker + uint64_t(notes.value(0x2040)), int64_t(maker));
    const std::vector<int64_t> wb = proc.values(0x0100, 2);
    const double unity = 256.0;
    setWhiteBalance(info, double(wb[0]), unity, double(wb[1]));
    for (const PresetTag & p : PRESETS)
    {
        if (!proc.has(p.tag))
            continue;
        const std::vector<int64_t> v = proc.values(p.tag, 2);
        addPreset(info, p.temperature, double(v[0]), unity, double(v[1]));
    }
    if (proc.has(0x0200))
    {
        std::vector<int64_t> m = proc.values(0x0200, 9);
        for (int64_t & v : m)
            v = int16_t(v);
        setMakerMatrix(info, m);
    }
    const std::vector<int64_t> black = proc.values(0x0600, 4);
    for (int i = 0; i < 4; ++i)
        info.black[i] = float(black[i]);
    info.white = float(MAX_12BIT);
    info.crop.x = int32_t(proc.value(0x0612));
    info.crop.y = int32_t(proc.value(0x0613));
    info.crop.width = int32_t(proc.value(0x0614));
    info.crop.height = int32_t(proc.value(0x0615));
    checkGeometry(info);
    const auto part = [&](uint16_t tag) { return Ifd(reader, maker + uint64_t(notes.value(tag)), int64_t(maker)); };
    readCapture(info, exif);
    info.lens = optionalTag([&]() { return exif.text(0xA434); });
    if (info.lens.empty())
        info.lens = optionalTag([&]() { return part(0x2010).text(0x0203); });
    info.picture_style = optionalTag([&]() { return modeName(part(0x2020).values(0x0520)[0]); });

    if (notes.has(0x2020))
    {
        const Ifd settings(reader, maker + uint64_t(notes.value(0x2020)), int64_t(maker));
        if (settings.has(0x0101) && settings.has(0x0102))
            addPreview(info, reader, maker + uint64_t(settings.value(0x0101)), uint64_t(settings.value(0x0102)));
    }
    return std::move(orf);
}

}
