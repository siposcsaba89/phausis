#include "formats.h"

#include <cstdlib>
#include <cstring>

namespace rawdecode
{

namespace
{
const size_t STREAM_HEADER = 7;
const uint64_t MIN_BITS_PER_PIXEL = 6;
const int MAX_12BIT = 4095;

class BitReader
{
public:
    BitReader(const uint8_t * data, size_t size) : m_p(data), m_end(data + size) {}

    uint32_t bits(int n)
    {
        if (n == 0)
            return 0;
        while (m_count < n)
        {
            uint8_t b = 0;
            if (m_p < m_end)
                b = *m_p++;
            else
                ++m_missing;
            m_acc = m_acc << 8 | b;
            m_count += 8;
        }
        m_count -= n;
        return uint32_t(m_acc >> m_count) & ((1u << n) - 1u);
    }
    bool overrun() const { return m_missing > 8; }

private:
    const uint8_t * m_p;
    const uint8_t * m_end;
    uint64_t m_acc = 0;
    int m_count = 0;
    int m_missing = 0;
};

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
    if ((west < north_west && north_west < north) || (north < north_west && north_west < west))
        return (dw > 32 || dn > 32) ? west + north - north_west : (west + north) >> 1;
    return dw > dn ? west : north;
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
        BitReader in(data.data() + STREAM_HEADER, data.size() - STREAM_HEADER);
        for (int32_t y = 0; y < height; ++y)
        {
            Context contexts[2];
            uint16_t * row = mosaic + size_t(y) * size_t(width);
            const uint16_t * up = y >= 2 ? row - 2 * ptrdiff_t(width) : nullptr;
            for (int32_t x = 0; x < width; ++x)
            {
                Context & c = contexts[x & 1];
                const int extra = c.calm < 3 ? 2 : 0;
                int n = 2 + extra;
                while (c.magnitude >> (n + extra))
                    ++n;
                if (n > 16)
                    throw Error(Status::Corrupt, "invalid ORF bit stream");

                const bool negative = in.bits(1) != 0;
                const int low = int(in.bits(2));
                int high = 0;
                while (high < 12 && in.bits(1) == 0)
                    ++high;
                if (high == 12)
                    high = int(in.bits(16 - n) >> 1);
                c.magnitude = high << n | int(in.bits(n));
                const int diff = (negative ? ~c.magnitude : c.magnitude) + c.trend;
                c.trend = (diff * 3 + c.trend) >> 5;
                c.calm = c.magnitude > 16 ? 0 : c.calm + 1;

                const int value = predict(row, up, x) + (diff * 4 | low);
                if (value < 0 || value > MAX_12BIT)
                    throw Error(Status::Corrupt, in.overrun() ? "truncated ORF bit stream" : "invalid ORF bit stream");
                row[x] = uint16_t(value);
            }
            if (in.overrun())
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
