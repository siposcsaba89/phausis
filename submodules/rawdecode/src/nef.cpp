#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include "camera_matrices.h"
#include "formats.h"
#include "nikon_compressed.h"

namespace rawdecode
{

namespace
{
const int64_t UNCOMPRESSED = 1;
const int64_t NIKON = 34713;
const size_t MAX_DIRECTORIES = 16;
const int32_t MOST_BORDER = 128; /// that the camera leaves out of its JPEG, on both sides together

enum NikonCompression
{
    SMALL = 8,
    HIGH_EFFICIENCY = 13,
    HIGH_EFFICIENCY_STAR = 14
};

enum class Packing
{
    Compressed,
    Words, /// 16 bits
    HighBitsFirst, /// packed without gaps
    LowBitsFirst /// packed, and the rows may have a multiple of 16 bytes
};

struct Strip
{
    uint64_t offset;
    uint64_t size;
};

void unpack(const uint8_t * in, int bits, bool is_low_first, int32_t width, uint16_t * out)
{
    uint32_t cache = 0;
    int count = 0;
    const uint32_t mask = (1u << bits) - 1;
    for (int32_t x = 0; x < width; ++x)
    {
        for (; count < bits; count += 8)
            cache = is_low_first ? cache | uint32_t(*in++) << count : cache << 8 | *in++;
        count -= bits;
        out[x] = uint16_t((is_low_first ? cache : cache >> count) & mask);
        if (is_low_first)
            cache >>= bits;
    }
}

class Nef : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    int bits = 0;
    Packing packing = Packing::Compressed;
    ByteOrder order = ByteOrder::Little;
    int32_t rows_per_strip = 0;
    size_t row_size = 0; /// when it is not compressed
    std::vector<Strip> strips;
    NikonTable table;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        if (packing == Packing::Compressed)
            return decodeNikon(reader.read(strips[0].offset, strips[0].size), table, bits, width, height, mosaic);
        for (size_t i = 0; i < strips.size(); ++i)
        {
            const int32_t first = int32_t(i) * rows_per_strip;
            const int32_t rows = std::min(rows_per_strip, height - first);
            const std::vector<uint8_t> data = reader.read(strips[i].offset, row_size * size_t(rows));
            for (int32_t y = 0; y < rows; ++y)
            {
                const uint8_t * in = data.data() + size_t(y) * row_size;
                uint16_t * out = mosaic + size_t(first + y) * size_t(width);
                if (packing == Packing::Words)
                    for (int32_t x = 0; x < width; ++x)
                        out[x] = u16(in + x * 2, order);
                else
                    unpack(in, bits, packing == Packing::LowBitsFirst, width, out);
            }
        }
    }
};

[[noreturn]] void throwUnsupported(const std::string & what)
{
    throw Error(Status::Unsupported, what);
}

/// The value is behind a version of four letters.
std::optional<int> compressionKind(const Ifd & notes)
{
    if (notes.has(0x0093))
        return int(notes.value(0x0093));
    if (!notes.has(0x0051))
        return std::nullopt;
    const std::vector<uint8_t> info = notes.bytes(0x0051, 12);
    return u16(&info[10], notes.byteOrder());
}

void readStrips(const Ifd & raw, Nef & nef, Reader & reader)
{
    const std::vector<int64_t> offsets = raw.values(0x0111);
    const std::vector<int64_t> sizes = raw.values(0x0117);
    nef.rows_per_strip = int32_t(std::clamp<int64_t>(raw.value(0x0116, nef.height), 1, nef.height));
    const size_t count = size_t((nef.height + nef.rows_per_strip - 1) / nef.rows_per_strip);
    if (offsets.size() != sizes.size() || offsets.size() != count)
        throw Error(Status::Corrupt, "invalid strips");
    for (size_t i = 0; i < count; ++i)
    {
        const Strip strip{uint64_t(offsets[i]), uint64_t(sizes[i])};
        if (strip.offset > reader.size() || strip.size > reader.size() - strip.offset)
            throw Error(Status::Corrupt, "truncated file");
        nef.strips.push_back(strip);
    }
}

void readPacking(const Ifd & raw, const Ifd & notes, Nef & nef, Reader & reader)
{
    const int64_t compression = raw.value(0x0103);
    const std::optional<int> kind = compressionKind(notes);
    const uint64_t size = nef.strips[0].size;
    const uint64_t rows = uint64_t(nef.rows_per_strip);
    const uint64_t width = uint64_t(nef.width);
    const uint64_t packed_row = (width * uint64_t(nef.bits) + 7) / 8;
    const uint64_t padded_row = (packed_row + 15) / 16 * 16;
    nef.order = raw.byteOrder();
    if (compression != UNCOMPRESSED && compression != NIKON)
        throwUnsupported("unknown compression " + std::to_string(compression) + " of a NEF");
    if (kind == HIGH_EFFICIENCY || kind == HIGH_EFFICIENCY_STAR)
        throwUnsupported("NEF with the compression High Efficiency is not supported");
    if (kind == SMALL || size == width * rows * 3)
        throwUnsupported("NEF in a reduced size (small raw) is not supported");
    if (size == width * rows * 2)
    {
        nef.packing = Packing::Words;
        nef.row_size = size_t(width * 2);
        if (compression == NIKON)
            nef.order = ByteOrder::Big;
        return;
    }
    if (size == packed_row * rows || size == padded_row * rows)
    {
        nef.packing = compression == NIKON ? Packing::LowBitsFirst : Packing::HighBitsFirst;
        nef.row_size = size_t(size / rows);
        return;
    }
    const std::vector<uint8_t> start = reader.read(nef.strips[0].offset, std::min<uint64_t>(size, 4));
    if (start == std::vector<uint8_t>{0xFF, 0x10, 0xFF, 0x50})
        throwUnsupported("NEF with the compression High Efficiency is not supported");
    if (compression != NIKON || nef.strips.size() != 1 || (!notes.has(0x0096) && !notes.has(0x008C)))
        throwUnsupported("unknown kind of NEF");
    nef.table = {notes.bytes(notes.has(0x0096) ? 0x0096 : 0x008C, 12), notes.byteOrder()};
    /// Each sample takes at least two bits, so a smaller stream cannot hold the image.
    if (size * 4 < width * uint64_t(nef.height))
        throw Error(Status::Corrupt, "truncated file");
}

/// Older cameras do not say which part belongs to the picture. The JPEG of the camera has its size.
Rect pictureArea(const Info & info, const Ifd & notes)
{
    const auto stored = optionalTag([&]() { return notes.values(0x0045, 4); });
    if (stored.size() >= 4)
    {
        const Rect area{int32_t(stored[0]), int32_t(stored[1]), int32_t(stored[2]), int32_t(stored[3])};
        if (area.width > info.width / 2 && area.height > info.height / 2)
            return area;
    }
    int32_t border_x = MOST_BORDER / 2;
    int32_t border_y = MOST_BORDER / 4;
    for (const Preview & preview : info.previews)
    {
        const int32_t x = info.width - preview.width;
        const int32_t y = info.height - preview.height;
        if (x >= 0 && y >= 0 && x <= MOST_BORDER && y <= MOST_BORDER)
        {
            border_x = x;
            border_y = y;
        }
    }
    /// The unused columns of some cameras are all on the right.
    const auto before = [](int32_t border) { return std::min(border / 2, 8) & ~1; };
    return {before(border_x), before(border_y), info.width - border_x, info.height - border_y};
}

std::string lensName(const Ifd & exif, const Ifd & notes)
{
    const std::string name = optionalTag([&]() { return exif.text(0xA434); });
    if (!name.empty())
        return name;
    const auto lens = optionalTag([&]() { return notes.fractions(0x0084, 4); });
    if (lens.size() != 4 || lens[0] <= 0.0 || lens[2] <= 0.0)
        return {};
    char text[80];
    if (lens[0] == lens[1])
        std::snprintf(text, sizeof(text), "%gmm f/%g", lens[0], lens[2]);
    else if (lens[2] == lens[3])
        std::snprintf(text, sizeof(text), "%g-%gmm f/%g", lens[0], lens[1], lens[2]);
    else
        std::snprintf(text, sizeof(text), "%g-%gmm f/%g-%g", lens[0], lens[1], lens[2], lens[3]);
    return text;
}

std::string styleName(const Ifd & notes)
{
    const std::vector<uint8_t> data = notes.bytes(0x0023, 28);
    const size_t start = data[0] == '0' && data[1] >= '3' ? 8 : 4;
    std::string name(data.begin() + ptrdiff_t(start), data.begin() + ptrdiff_t(start) + 20);
    name = name.substr(0, name.find('\0'));
    for (size_t i = 0; i < name.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < ' ' || c > '~')
            return {};
        name[i] = char(i ? std::tolower(c) : std::toupper(c));
    }
    return name;
}

Ifd openNotes(Reader & reader, const Ifd & exif)
{
    const uint64_t offset = exif.dataOffset(0x927C);
    const std::vector<uint8_t> start = reader.read(offset, 10);
    if (!std::equal(start.begin(), start.begin() + 6, "Nikon\0"))
        throwUnsupported("unknown maker notes of a NEF");
    return Ifd::atHeader(reader, offset + 10);
}
}

std::unique_ptr<Format> openNef(Reader & reader, Info & info)
{
    const std::vector<uint8_t> magic = reader.read(0, 8);
    const ByteOrder order = magic[0] == 'M' ? ByteOrder::Big : ByteOrder::Little;
    if (magic[0] != magic[1] || (magic[0] != 'I' && magic[0] != 'M') || u16(&magic[2], order) != 42)
        return nullptr;
    const Ifd ifd0 = Ifd::atHeader(reader, 0);
    const uint16_t dng_version = 0xC612;
    if (!ifd0.text(0x010F).starts_with("NIKON") || ifd0.has(dng_version) || !ifd0.has(0x014A))
        return nullptr;
    info.make = ifd0.text(0x010F);
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));
    if (info.model.starts_with("COOLPIX"))
        throwUnsupported("raw files of Nikon Coolpix cameras are not supported");

    std::optional<Ifd> raw;
    const std::vector<int64_t> directories = ifd0.values(0x014A);
    for (size_t i = 0; i < std::min(directories.size(), MAX_DIRECTORIES); ++i)
    {
        const Ifd directory(reader, uint64_t(directories[i]), 0, order);
        if (directory.has(0x0201) && directory.has(0x0202))
            addPreview(info, reader, uint64_t(directory.value(0x0201)), uint64_t(directory.value(0x0202)));
        if (directory.has(0x828E) && directory.value(0x00FE, 0) == 0 && !raw)
            raw.emplace(directory);
    }
    if (!raw)
        throwUnsupported("no sensor data in this NEF");
    const Ifd exif(reader, uint64_t(ifd0.value(0x8769)), 0, order);
    const Ifd notes = openNotes(reader, exif);

    auto nef = std::make_unique<Nef>();
    const auto side = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(raw->value(tag), 0, 1 << 20)); };
    nef->width = info.width = side(0x0100);
    nef->height = info.height = side(0x0101);
    nef->bits = int(raw->value(0x0102));
    if (nef->bits != 12 && nef->bits != 14)
        throwUnsupported("NEF with " + std::to_string(nef->bits) + " bits");
    const std::vector<int64_t> colours = raw->values(0x828E, 4);
    for (size_t i = 0; i < 4; ++i)
        info.cfa[i] = uint8_t(std::clamp<int64_t>(colours[i], 0, 3));
    info.white = float((1 << nef->bits) - 1);
    info.crop = {0, 0, info.width, info.height};
    checkGeometry(info);
    readStrips(*raw, *nef, reader);
    readPacking(*raw, notes, *nef, reader);

    if (notes.has(0x003D))
    {
        const std::vector<int64_t> black = notes.values(0x003D, 4);
        for (size_t i = 0; i < 4; ++i)
            info.black[i] = float(black[i]) / float(1 << (14 - nef->bits));
    }
    if (!notes.has(0x000C))
        throwUnsupported("no white balance in this NEF");
    const std::vector<double> balance = notes.fractions(0x000C, 4);
    setWhiteBalance(info, balance[0], (balance[2] + balance[3]) / 2.0, balance[1]);
    setListedMatrix(info);
    if (const uint16_t white = findCameraMatrix(info.model)->white)
        info.white = float(white);
    info.crop = pictureArea(info, notes);
    checkGeometry(info);

    readCapture(info, exif);
    if (info.iso.value_or(0) == 0)
        if (const auto iso = optionalTag([&]() { return notes.bytes(0x0025, 1); }); !iso.empty() && iso[0])
            info.iso = uint32_t(std::lround(100.0 * std::exp2(iso[0] / 12.0 - 5.0)));
    info.lens = lensName(exif, notes);
    info.picture_style = optionalTag([&]() { return styleName(notes); });
    return nef;
}

}
