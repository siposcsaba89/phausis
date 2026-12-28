#include "formats.h"
#include "lossless_jpeg.h"
#include "picture_settings.h"
#include "unpack.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
const int64_t COMPRESSION_NONE = 1;
const int64_t COMPRESSION_SONY = 32767;
const int64_t COMPRESSION_LOSSLESS_JPEG = 7;
const uint16_t MAX_14BIT = 16383;

uint32_t u32be(const uint8_t * p)
{
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

void decryptSr2(std::vector<uint8_t> & data, uint32_t key)
{
    uint32_t pad[128];
    for (int i = 0; i < 4; ++i)
        pad[i] = key = key * 48828125u + 1u;
    pad[3] = pad[3] << 1 | (pad[0] ^ pad[2]) >> 31;
    for (int i = 4; i < 127; ++i)
        pad[i] = (pad[i - 4] ^ pad[i - 2]) << 1 | (pad[i - 3] ^ pad[i - 1]) >> 31;
    for (size_t i = 127, at = 0; at + 4 <= data.size(); ++i, at += 4)
    {
        const uint32_t word = pad[i & 127] = pad[(i + 1) & 127] ^ pad[(i + 65) & 127];
        const uint32_t plain = u32be(&data[at]) ^ word;
        for (int b = 0; b < 4; ++b)
            data[at + b] = uint8_t(plain >> (24 - 8 * b));
    }
}

std::vector<uint16_t> buildCurve(const std::vector<int64_t> & points)
{
    std::vector<uint16_t> curve(4096);
    uint32_t value = 0;
    size_t segment = 0;
    for (size_t i = 0; i < curve.size(); ++i)
    {
        curve[i] = uint16_t(std::min<uint32_t>(value, MAX_14BIT));
        while (segment < 4 && int64_t(i) >= points[segment] >> 2)
            ++segment;
        value += 1u << segment;
    }
    return curve;
}

/// Uncompressed 16-bit samples, or Sony's 8 bits per pixel blocks if there is a curve.
class ArwStrip : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    std::vector<uint16_t> curve;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        const std::vector<uint8_t> data = reader.read(offset, size);
        if (curve.empty())
        {
            unpackWords(data.data(), ByteOrder::Little, {mosaic, size_t(width) * size_t(height)});
            return;
        }
        const uint8_t * block = data.data();
        for (int32_t y = 0; y < height; ++y)
        {
            uint16_t * row = mosaic + size_t(y) * size_t(width);
            for (int32_t x = 0; x < width; x += 32)
                for (int parity = 0; parity < 2; ++parity, block += 16)
                    decodeBlock(block, row + x + parity);
        }
    }

private:
    void decodeBlock(const uint8_t * block, uint16_t * out) const
    {
        const uint32_t head = u32(block);
        const uint32_t max = head & 0x7FF;
        const uint32_t min = head >> 11 & 0x7FF;
        const uint32_t max_at = head >> 22 & 15;
        const uint32_t min_at = head >> 26 & 15;
        int shift = 0;
        while (shift < 4 && int32_t(0x80 << shift) <= int32_t(max) - int32_t(min))
            ++shift;
        int bit = 30;
        for (uint32_t i = 0; i < 16; ++i)
        {
            uint32_t v;
            if (i == max_at)
                v = max;
            else if (i == min_at)
                v = min;
            else
            {
                const int byte = bit >> 3;
                const uint32_t two = block[byte] | (byte < 15 ? uint32_t(block[byte + 1]) << 8 : 0u);
                v = std::min<uint32_t>(((two >> (bit & 7) & 0x7F) << shift) + min, 0x7FF);
                bit += 7;
            }
            out[i * 2] = curve[v << 1];
        }
    }
};

/// Lossless JPEG tiles whose four components are the 2x2 Bayer cell.
class ArwTiles : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    int32_t tile_width = 0;
    int32_t tile_height = 0;
    std::vector<int64_t> offsets;
    std::vector<int64_t> sizes;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        const int32_t columns = (width + tile_width - 1) / tile_width;
        for (size_t i = 0; i < offsets.size(); ++i)
        {
            const std::vector<uint8_t> data = reader.read(uint64_t(offsets[i]), uint64_t(sizes[i]));
            const LosslessJpeg jpeg(data.data(), data.size());
            if (jpeg.components() != 4 || jpeg.width() * 2 != tile_width || jpeg.height() * 2 != tile_height)
                throw Error(Status::Unsupported, "unsupported ARW tile layout");
            const int32_t left = int32_t(i) % columns * tile_width;
            const int32_t top = int32_t(i) / columns * tile_height;
            const int32_t cells = std::min(tile_width, width - left) / 2;
            jpeg.decode([&](int y, const uint16_t * in) {
                if (top + y * 2 + 1 >= height)
                    return;
                uint16_t * upper = mosaic + size_t(top + y * 2) * size_t(width) + left;
                uint16_t * lower = upper + width;
                for (int32_t x = 0; x < cells; ++x, in += 4)
                {
                    upper[x * 2] = in[0];
                    upper[x * 2 + 1] = in[1];
                    lower[x * 2] = in[2];
                    lower[x * 2 + 1] = in[3];
                }
            });
        }
    }
};

std::unique_ptr<Format> openStrip(Reader & reader, const Ifd & raw, const Info & info, int64_t compression)
{
    std::unique_ptr<ArwStrip> strip(new ArwStrip());
    strip->width = info.width;
    strip->height = info.height;
    strip->offset = uint64_t(raw.value(0x0111));
    strip->size = uint64_t(raw.value(0x0117));
    const uint64_t pixels = uint64_t(info.width) * uint64_t(info.height);
    const bool single = raw.values(0x0111).size() == 1;
    if (single && compression == COMPRESSION_SONY && strip->size == pixels && info.width % 32 == 0)
        strip->curve = buildCurve(raw.values(0x7010, 4));
    else if (!single || compression != COMPRESSION_NONE || strip->size != pixels * 2)
        throw Error(Status::Unsupported, "ARW compression " + std::to_string(compression) + " is not supported");
    if (strip->offset > reader.size() || strip->size > reader.size() - strip->offset)
        throw Error(Status::Corrupt, "truncated file");
    return std::move(strip);
}

std::unique_ptr<Format> openTiles(Reader & reader, const Ifd & raw, const Info & info)
{
    if (raw.value(0x0115, 1) != 1)
        throw Error(Status::Unsupported, "reduced-size lossless ARW is not supported");
    std::unique_ptr<ArwTiles> tiles(new ArwTiles());
    tiles->width = info.width;
    tiles->height = info.height;
    const int64_t tile_width = raw.value(0x0142), tile_height = raw.value(0x0143);
    if (tile_width < 2 || tile_height < 2 || tile_width > 1 << 16 || tile_height > 1 << 16 ||
        info.width % 2 || info.height % 2)
        throw Error(Status::Corrupt, "invalid tile size");
    tiles->tile_width = int32_t(tile_width);
    tiles->tile_height = int32_t(tile_height);
    tiles->offsets = raw.values(0x0144);
    tiles->sizes = raw.values(0x0145);
    const uint64_t count = uint64_t((info.width + tile_width - 1) / tile_width) *
        uint64_t((info.height + tile_height - 1) / tile_height);
    if (tiles->offsets.size() != count || tiles->sizes.size() != count)
        throw Error(Status::Corrupt, "invalid tile count");
    for (size_t i = 0; i < count; ++i)
        if (uint64_t(tiles->offsets[i]) > reader.size() ||
            uint64_t(tiles->sizes[i]) > reader.size() - uint64_t(tiles->offsets[i]))
            throw Error(Status::Corrupt, "truncated file");
    return std::move(tiles);
}

struct PresetTag
{
    uint16_t tag;
    float temperature;
};
const PresetTag PRESETS[] = {{0x782D, 2500.f}, {0x782C, 3200.f}, {0x7824, 4500.f}, {0x782B, 6000.f}, {0x782A, 8500.f}};

void readPictureSettings(Reader & reader, const Ifd & exif, Info & info)
{
    const uint64_t maker = exif.dataOffset(0x927C);
    const std::vector<uint8_t> id = reader.read(maker, 4);
    const bool has_header = std::memcmp(id.data(), "SONY", 4) == 0 || std::memcmp(id.data(), "VHAB", 4) == 0;
    const Ifd notes(reader, maker + (has_header ? 12 : 0));
    const uint16_t range_optimizer = 0xB025, contrast = 0x2004, saturation = 0x2005, picture_effect = 0x200E;
    info.picture_style = notes.text(0xB020);
    info.tone_adjusted = anyOf({isChanged(notes, range_optimizer), isChanged(notes, contrast), isChanged(notes, saturation)});
    info.has_creative_filter = isChanged(notes, picture_effect);
}

/// The EXIF has no number for Adobe RGB. Its rule for file names calls it R03.
std::optional<ColourSpace> readColourSpace(Reader & reader, const Ifd & exif)
{
    if (const auto known = exifColourSpace(exif))
        return known;
    return optionalTag([&]() {
        const Ifd names(reader, uint64_t(exif.value(0xA005)));
        return names.text(1) == "R03" ? std::optional(ColourSpace::AdobeRgb) : std::nullopt;
    });
}
}

std::unique_ptr<Format> openArw(Reader & reader, Info & info)
{
    const std::vector<uint8_t> magic = reader.read(0, 8);
    if (magic[0] != 'I' || magic[1] != 'I' || u16(&magic[2]) != 42)
        return nullptr;
    const Ifd ifd0(reader, u32(&magic[4]));
    info.make = ifd0.text(0x010F);
    const uint16_t dng_version = 0xC612;
    if (info.make.compare(0, 4, "SONY") != 0 || ifd0.has(dng_version))
        return nullptr;
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    const Ifd raw(reader, uint64_t(ifd0.value(0x014A)));
    const int64_t width = raw.value(0x0100), height = raw.value(0x0101);
    if (width > 1 << 16 || height > 1 << 16)
        throw Error(Status::Corrupt, "invalid image size");
    info.width = int32_t(width);
    info.height = int32_t(height);
    const int64_t compression = raw.value(0x0103);
    std::unique_ptr<Format> format = compression == COMPRESSION_LOSSLESS_JPEG ?
        openTiles(reader, raw, info) : openStrip(reader, raw, info, compression);

    const std::vector<int64_t> cfa = raw.values(0x828E, 4);
    for (int i = 0; i < 4; ++i)
        info.cfa[i] = uint8_t(cfa[i]);
    info.crop.width = info.width;
    info.crop.height = info.height;
    if (raw.has(0xC61F) && raw.has(0xC620))
    {
        const std::vector<int64_t> origin = raw.values(0xC61F, 2), size = raw.values(0xC620, 2);
        info.crop.x = int32_t(origin[0]);
        info.crop.y = int32_t(origin[1]);
        info.crop.width = int32_t(size[0]);
        info.crop.height = int32_t(size[1]);
    }

    const Ifd priv(reader, u32(ifd0.bytes(0xC634, 4).data()));
    const int64_t sr2_offset = priv.value(0x7200);
    std::vector<uint8_t> sr2_data = reader.read(uint64_t(sr2_offset), uint64_t(priv.value(0x7201)));
    decryptSr2(sr2_data, u32(reader.read(priv.dataOffset(0x7221), 4).data()));
    MemoryReader sr2_reader(std::move(sr2_data));
    const Ifd sr2(sr2_reader, 0, -sr2_offset);

    const std::vector<int64_t> black = (sr2.has(0x7310) ? sr2 : raw).values(0x7310, 4);
    setBayerBlack(info, {float(black[0]), float(black[1]), float(black[2]), float(black[3])});
    info.white = float(sr2.value(0x787F, MAX_14BIT));
    const std::vector<int64_t> wb = (sr2.has(0x7313) ? sr2 : raw).values(0x7313, 4);
    setWhiteBalance(info, double(wb[0]), (wb[1] + wb[2]) / 2.0, double(wb[3]));
    if (sr2.has(0x7800))
        setMakerMatrix(info, sr2.values(0x7800, 9));
    for (const PresetTag & p : PRESETS)
    {
        if (!sr2.has(p.tag))
            continue;
        const std::vector<int64_t> v = sr2.values(p.tag, 3);
        addPreset(info, p.temperature, double(v[0]), double(v[1]), double(v[2]));
    }
    checkGeometry(info);
    if (ifd0.has(0x8769))
    {
        const auto exif = [&]() { return Ifd(reader, uint64_t(ifd0.value(0x8769))); };
        optionalTag([&]() { readCapture(info, exif()); });
        info.lens = optionalTag([&]() { return exif().text(0xA434); });
        optionalTag([&]() { readPictureSettings(reader, exif(), info); });
        info.preview_colour_space = optionalTag([&]() { return readColourSpace(reader, exif()); });
    }

    if (ifd0.has(0x0201) && ifd0.has(0x0202))
        addPreview(info, reader, uint64_t(ifd0.value(0x0201)), uint64_t(ifd0.value(0x0202)));
    if (ifd0.next())
    {
        const Ifd thumb(reader, ifd0.next());
        if (thumb.has(0x0201) && thumb.has(0x0202))
            addPreview(info, reader, uint64_t(thumb.value(0x0201)), uint64_t(thumb.value(0x0202)));
    }
    return format;
}

}
