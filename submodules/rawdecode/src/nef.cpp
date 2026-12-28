#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include "camera_matrices.h"
#include "formats.h"
#include "nikon_compressed.h"
#include "picture_settings.h"
#include "unpack.h"

namespace rawdecode
{

namespace
{
const int64_t UNCOMPRESSED = 1;
const int64_t NIKON = 34713;
const size_t MAX_DIRECTORIES = 16;
const size_t GROUP_PIXELS = 10, GROUP_BYTES = 16;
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
    Groups, /// 10 samples of 12 bits and an empty byte, high bits first
    LowBitsFirst /// packed, and the rows may have a multiple of 16 bytes
};

/// Of cameras whose files hold no JPEG of the same size.
struct PictureSize
{
    std::string_view model;
    int32_t width;
    int32_t height;
};
const PictureSize PICTURE_SIZES[] = {
    {"NIKON D100", 3008, 2000},
    {"NIKON D1H", 2000, 1312},
    {"E8400", 3264, 2448},
    {"E8800", 3264, 2448},
};

struct Strip
{
    uint64_t offset;
    uint64_t size;
};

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
    bool is_interlaced = false; /// first the even rows, then the odd ones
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
                const std::span in = std::span(data).subspan(size_t(y) * row_size, row_size);
                const std::span out(mosaic + size_t(rowOf(first + y)) * size_t(width), size_t(width));
                if (packing == Packing::Words)
                    unpackWords(in.data(), order, out);
                else if (packing == Packing::Groups)
                    unpackGroups(in, out);
                else if (packing == Packing::LowBitsFirst)
                    unpackBits<BitOrder::LowFirst>(in, bits, out);
                else
                    unpackBits<BitOrder::HighFirst>(in, bits, out);
            }
        }
    }

private:
    int32_t rowOf(int32_t stored) const
    {
        const int32_t even_rows = (height + 1) / 2;
        if (!is_interlaced)
            return stored;
        return stored < even_rows ? stored * 2 : (stored - even_rows) * 2 + 1;
    }
    static void unpackGroups(std::span<const uint8_t> in, std::span<uint16_t> out)
    {
        for (size_t i = 0; i < out.size() / GROUP_PIXELS; ++i)
            unpackBits<BitOrder::HighFirst>(in.subspan(i * GROUP_BYTES, GROUP_BYTES), 12, out.subspan(i * GROUP_PIXELS, GROUP_PIXELS));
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

/// The file of the D100 names a width that leaves out the end of the last group.
void widenToGroups(const Ifd & raw, Nef & nef, Info & info)
{
    const int64_t groups = (int64_t(nef.width) + GROUP_PIXELS - 1) / GROUP_PIXELS;
    if (raw.value(0x0103) != NIKON || nef.bits != 12 || raw.value(0x0117) != groups * int64_t(GROUP_BYTES) * nef.height)
        return;
    nef.packing = Packing::Groups;
    nef.width = info.width = int32_t(groups * GROUP_PIXELS);
    nef.row_size = size_t(groups) * GROUP_BYTES;
}

void readPacking(const Ifd & raw, const Ifd & notes, bool is_bridge_camera, Nef & nef, Reader & reader)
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
    if (nef.packing == Packing::Groups)
        return;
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
        nef.is_interlaced = is_bridge_camera && compression == UNCOMPRESSED;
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
    for (const PictureSize & size : PICTURE_SIZES)
        if (size.model == info.model && size.width <= info.width && size.height <= info.height)
        {
            border_x = info.width - size.width;
            border_y = info.height - size.height;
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

struct Notes
{
    Ifd tags;
    uint64_t base; /// where their offsets count from
};

/// The oldest cameras write a directory without a header, with the offsets of the file.
Notes openNotes(Reader & reader, const Ifd & exif)
{
    const uint64_t offset = exif.dataOffset(0x927C);
    const std::vector<uint8_t> start = reader.read(offset, 10);
    if (std::equal(start.begin(), start.begin() + 6, "Nikon\0"))
        return {Ifd::atHeader(reader, offset + 10), offset + 10};
    const uint16_t version = 0x0001;
    if (u16(&start[2], exif.byteOrder()) != version)
        throwUnsupported("unknown maker notes of a NEF");
    return {Ifd(reader, offset, 0, exif.byteOrder()), 0};
}

/// A small picture for files that have no other.
void addPreviewOfNotes(Info & info, Reader & reader, const Notes & notes)
{
    optionalTag([&]() {
        const Ifd small(reader, notes.base + uint64_t(notes.tags.value(0x0011)), int64_t(notes.base), notes.tags.byteOrder());
        addPreview(info, reader, notes.base + uint64_t(small.value(0x0201)), uint64_t(small.value(0x0202)));
        return true;
    });
}

void readWhiteBalance(Info & info, const Ifd & notes)
{
    if (notes.has(0x000C))
    {
        const std::vector<double> balance = notes.fractions(0x000C, 4);
        return setWhiteBalance(info, balance[0], (balance[2] + balance[3]) / 2.0, balance[1]);
    }
    const uint16_t of_d100 = 0x0097, of_coolpix = 0x0014;
    if (notes.has(of_d100))
    {
        const std::vector<uint8_t> data = notes.bytes(of_d100, 80);
        const auto number = [&](size_t at) { return double(u16(&data[at], notes.byteOrder())); };
        if (std::equal(data.begin(), data.begin() + 4, "0100"))
            return setWhiteBalance(info, number(72), (number(76) + number(78)) / 2.0, number(74));
    }
    if (notes.has(of_coolpix) && notes.count(of_coolpix) == 2560)
    {
        const std::vector<uint8_t> data = notes.bytes(of_coolpix, 2560);
        for (const auto & [at, temperature] : {std::pair<size_t, float>{1284, 3000.0f}, {1256, 5200.0f}, {1324, 6000.0f}, {1380, 8000.0f}})
            addPreset(info, temperature, u16(&data[at], ByteOrder::Big), 256.0, u16(&data[at + 2], ByteOrder::Big));
        return setWhiteBalance(info, u16(&data[1248], ByteOrder::Big), 256.0, u16(&data[1250], ByteOrder::Big));
    }
    throwUnsupported("no white balance in this NEF");
}

void readIso(Info & info, const Ifd & notes)
{
    if (info.iso.value_or(0) != 0)
        return;
    if (const auto iso = optionalTag([&]() { return notes.bytes(0x0025, 1); }); !iso.empty() && iso[0])
        info.iso = uint32_t(std::lround(100.0 * std::exp2(iso[0] / 12.0 - 5.0)));
    else if (const auto old = optionalTag([&]() { return notes.values(0x0002, 2); }); !old.empty() && old[1])
        info.iso = old[1];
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
    if (info.model.starts_with("COOLPIX") && info.model != "COOLPIX A")
        throwUnsupported("raw files of Nikon Coolpix cameras are not supported");
    if (info.model == "NIKON D1X")
        throwUnsupported("the pixels of the NIKON D1X are not square, which is not supported");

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
    const Notes opened = openNotes(reader, exif);
    const Ifd & notes = opened.tags;
    if (info.previews.empty())
        addPreviewOfNotes(info, reader, opened);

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
    if (std::ranges::max(colours) > 2)
        throwUnsupported("the colour filters of the " + info.model + " are not red, green and blue");
    info.white = float((1 << nef->bits) - 1);
    info.crop = {0, 0, info.width, info.height};
    widenToGroups(*raw, *nef, info);
    checkGeometry(info);
    readStrips(*raw, *nef, reader);
    const bool is_bridge_camera = info.model.starts_with("E8");
    readPacking(*raw, notes, is_bridge_camera, *nef, reader);

    const CameraMatrix * listed = findCameraMatrix(info.model);
    if (notes.has(0x003D))
    {
        const std::vector<int64_t> black = notes.values(0x003D, 4);
        const float scale = 1.0f / float(1 << (14 - nef->bits));
        setBayerBlack(info, {float(black[0]) * scale, float(black[1]) * scale, float(black[2]) * scale, float(black[3]) * scale});
    }
    else if (!listed)
        throwUnsupported("the black level of the " + info.model + " is not known");
    readWhiteBalance(info, notes);
    setListedMatrix(info);
    if (listed && listed->white)
        info.white = std::ldexp(float(listed->white), nef->bits - std::bit_width(listed->white));
    info.crop = pictureArea(info, notes);
    checkGeometry(info);

    readCapture(info, exif);
    readIso(info, notes);
    info.lens = lensName(exif, notes);
    info.picture_style = optionalTag([&]() { return styleName(notes); });
    const uint16_t active_d_lighting = 0x0022;
    info.tone_adjusted = isChanged(notes, active_d_lighting);
    info.preview_colour_space = colourSpace(notes, 0x001E, 1);
    return nef;
}

}
