#include "cr2_colour_data.h"
#include "formats.h"
#include "lossless_jpeg.h"
#include "picture_settings.h"

#include <algorithm>

namespace rawdecode
{

namespace
{
/// By the value of the tag, from 1. Red is 0, green 1, blue 2.
const std::array<uint8_t, 4> PATTERNS[] = {{0, 1, 1, 2}, {2, 1, 1, 0}, {1, 2, 0, 1}, {1, 0, 2, 1}};
const uint64_t LONGEST_JPEG_HEADER = 4096;

class Cr2 : public Format
{
public:
    int32_t width = 0;
    int32_t height = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    int32_t strip_count = 0; /// number of strips of strip_width, followed by one of last_width
    int32_t strip_width = 0;
    int32_t last_width = 0;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        const std::vector<uint8_t> data = reader.read(offset, size);
        const LosslessJpeg jpeg(data.data(), data.size());
        const size_t samples = size_t(jpeg.width()) * size_t(jpeg.components());
        if (samples * size_t(jpeg.height()) != size_t(width) * size_t(height))
            throw Error(Status::Corrupt, "JPEG size does not match the sensor");

        int32_t strip = 0;
        int32_t row = 0;
        int32_t column = 0;
        int32_t current_width = strip_count ? strip_width : last_width;
        jpeg.decode([&](int, const uint16_t * in) {
            for (size_t left = samples; left;)
            {
                const size_t n = std::min(left, size_t(current_width - column));
                std::copy(in, in + n, mosaic + size_t(row) * size_t(width) + size_t(strip) * size_t(strip_width) + column);
                in += n;
                left -= n;
                column += int32_t(n);
                if (column < current_width)
                    continue;
                column = 0;
                if (++row < height)
                    continue;
                row = 0;
                ++strip;
                current_width = strip < strip_count ? strip_width : last_width;
            }
        });
    }
};
}

std::string canonStyleName(int64_t style)
{
    switch (style)
    {
    case 0x81: return "Standard";
    case 0x82: return "Portrait";
    case 0x83: return "Landscape";
    case 0x84: return "Neutral";
    case 0x85: return "Faithful";
    case 0x86: return "Monochrome";
    case 0x87: return "Auto";
    default: return {};
    }
}

std::unique_ptr<Format> openCr2(Reader & reader, Info & info)
{
    if (reader.size() < 16)
        return nullptr;
    const std::vector<uint8_t> magic = reader.read(0, 16);
    if (magic[0] != 'I' || magic[1] != 'I' || u16(&magic[2]) != 42 || magic[8] != 'C' || magic[9] != 'R' || magic[10] != 2)
        return nullptr;
    const Ifd ifd0(reader, u32(&magic[4]));
    info.make = ifd0.text(0x010F);
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    const Ifd raw(reader, u32(&magic[12]));
    const Ifd exif(reader, uint64_t(ifd0.value(0x8769)));
    const Ifd notes(reader, exif.dataOffset(0x927C));
    std::unique_ptr<Cr2> cr2(new Cr2());
    const std::vector<int64_t> sensor = notes.values(0x00E0, 9);
    cr2->width = info.width = int32_t(sensor[1]);
    cr2->height = info.height = int32_t(sensor[2]);
    info.crop.x = int32_t(sensor[5]);
    info.crop.y = int32_t(sensor[6]);
    info.crop.width = int32_t(sensor[7] - sensor[5] + 1);
    info.crop.height = int32_t(sensor[8] - sensor[6] + 1);
    const int64_t pattern = raw.value(0xC5E0, 1);
    if (pattern < 1 || pattern > std::ssize(PATTERNS))
        throw Error(Status::Unsupported, "unknown CR2 colour filter layout");
    setBayerPattern(info, PATTERNS[pattern - 1]);

    cr2->offset = uint64_t(raw.value(0x0111));
    cr2->size = uint64_t(raw.value(0x0117));
    if (cr2->offset > reader.size() || cr2->size > reader.size() - cr2->offset)
        throw Error(Status::Corrupt, "truncated file");
    cr2->last_width = info.width;
    if (raw.has(0xC640))
    {
        const std::vector<int64_t> strips = raw.values(0xC640, 3);
        if (strips[0])
        {
            for (size_t i = 0; i < 3; ++i)
                if (strips[i] < 0 || strips[i] > info.width)
                    throw Error(Status::Corrupt, "invalid strip size");
            cr2->strip_count = int32_t(strips[0]);
            cr2->strip_width = int32_t(strips[1]);
            cr2->last_width = int32_t(strips[2]);
        }
    }
    const int64_t covered = int64_t(cr2->strip_count) * cr2->strip_width + cr2->last_width;
    if (cr2->last_width <= 0 || (cr2->strip_count && cr2->strip_width <= 0) || covered != info.width)
        throw Error(Status::Unsupported, "reduced-size CR2 is not supported");

    readCr2ColourData(notes, [&] {
        const std::vector<uint8_t> head = reader.read(cr2->offset, std::min(cr2->size, LONGEST_JPEG_HEADER));
        return LosslessJpeg(head.data(), head.size()).precision();
    }, info);
    checkGeometry(info);
    readCapture(info, exif);
    info.lens = optionalTag([&]() { return exif.text(0xA434); });
    if (info.lens.empty())
        info.lens = optionalTag([&]() { return notes.text(0x0095); });
    info.picture_style = optionalTag([&]() { return canonStyleName(notes.values(0x00A0, 11)[10]); });
    readCanonSettings(info, notes, exif);
    /// Each sample takes at least one bit, so a smaller stream cannot hold the image.
    if (cr2->size * 8 < uint64_t(info.width) * uint64_t(info.height))
        throw Error(Status::Corrupt, "truncated file");

    if (ifd0.has(0x0111) && ifd0.has(0x0117))
        addPreview(info, reader, uint64_t(ifd0.value(0x0111)), uint64_t(ifd0.value(0x0117)));
    if (ifd0.next())
    {
        const Ifd thumb(reader, ifd0.next());
        if (thumb.has(0x0201) && thumb.has(0x0202))
            addPreview(info, reader, uint64_t(thumb.value(0x0201)), uint64_t(thumb.value(0x0202)));
    }
    return std::move(cr2);
}

}
