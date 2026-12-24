#include "camera_matrices.h"
#include "formats.h"
#include "picture_settings.h"
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
#include "rw2_differences.h"
#endif

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
const float BLACK_ABOVE_TAG = 15.0f; /// the black level is this much higher than the tag tells

class Rw2 : public Format
{
public:
    using Decoder = void (*)(std::span<const uint8_t> data, int32_t width, int32_t height, const Rect & picture, uint16_t * mosaic);

    int32_t width = 0;
    int32_t height = 0;
    Rect picture;
    uint64_t offset = 0;
    uint64_t size = 0;
    Decoder decoder = nullptr;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        decoder(reader.read(offset, size), width, height, picture, mosaic);
    }
};

/// Sets how the samples are read, or throws when this program cannot.
void chooseDecoder(Rw2 & rw2, int64_t raw_format)
{
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
    if (raw_format == 4)
    {
        rw2.size = rw2::differencesSize(rw2.width, rw2.height);
        rw2.decoder = rw2::decodeDifferences;
        return;
    }
#else
    if (raw_format == 4)
        throw Error(Status::Unsupported, "this build of the program leaves out the compression of this Panasonic file (RawFormat 4)");
#endif
    throw Error(Status::Unsupported, "Panasonic files with RawFormat " + std::to_string(raw_format) + " are not supported");
}

/// Like the JPEG in the file. The tags 0x2F to 0x32 cut it to the aspect ratio that was set in the camera, which is not used.
Rect pictureArea(const Ifd & tags)
{
    const auto edge = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(tags.value(tag), 0, 1 << 20)); };
    const int32_t top = edge(0x0004), left = edge(0x0005), bottom = edge(0x0006), right = edge(0x0007);
    return {left, top, right - left, bottom - top};
}

void readPattern(Info & info, const Ifd & tags)
{
    const std::array<uint8_t, 4> patterns[] = {{0, 1, 1, 2}, {1, 0, 2, 1}, {1, 2, 0, 1}, {2, 1, 1, 0}};
    const int64_t pattern = tags.value(0x0009);
    if (pattern < 1 || pattern > int64_t(std::size(patterns)))
        throw Error(Status::Unsupported, "the sensor of the " + info.model + " has no known colour filters");
    setBayerPattern(info, patterns[pattern - 1]);
}

void readLevels(Info & info, const Ifd & tags)
{
    const auto black = [&](uint16_t tag) { return float(tags.value(tag)) + BLACK_ABOVE_TAG; };
    const std::array<float, 3> of_colours{black(0x001C), black(0x001D), black(0x001E)};
    std::ranges::transform(std::span(info.cfa).first(4), info.black.begin(), [&](uint8_t colour) { return of_colours[colour]; });
    const CameraMatrix * listed = findCameraMatrix(info.model);
    info.white = listed && listed->white ? float(listed->white) : float((1 << tags.value(0x000A)) - 1);
}

/// Groups of the EXIF number of the light, red, green and blue. The temperatures are those that fit camera_matrices.cpp, median of 115 cameras.
void readPresets(Info & info, const Ifd & tags)
{
    const std::vector<uint8_t> data = optionalTag([&]() { return tags.bytes(0x0027, 2); });
    const size_t record = 8;
    const std::pair<int, float> lights[] = {{24, 3200.0f}, {9, 5200.0f}, {10, 5850.0f}, {11, 6600.0f}};
    const auto word = [&](size_t at) { return int(u16(&data[at], tags.byteOrder())); };
    for (size_t at = 2; at + record <= data.size() && at < 2 + size_t(word(0)) * record; at += record)
        for (const auto & [light, temperature] : lights)
            if (word(at) == light)
                addPreset(info, temperature, word(at + 2), word(at + 4), word(at + 6));
}

std::string styleName(int64_t style)
{
    switch (style)
    {
    case 1: return "Standard";
    case 2: return "Vivid";
    case 3: return "Natural";
    case 4: return "Monochrome";
    case 5: return "Scenery";
    case 6: return "Portrait";
    case 8: return "Cinelike D";
    case 9: return "Cinelike V";
    case 11: return "L.Monochrome";
    case 12: return "Like709";
    case 15: return "L.Monochrome D";
    default: return {};
    }
}

/// Bodies of Leica that Panasonic makes write the same notes under another name.
std::optional<Ifd> openNotes(Reader & reader, const Ifd & exif, uint64_t tiff)
{
    const uint64_t offset = exif.dataOffset(0x927C);
    const std::vector<uint8_t> start = reader.read(offset, 12);
    if (std::memcmp(start.data(), "Panasonic\0\0\0", 12) == 0)
        return Ifd(reader, offset + 12, int64_t(tiff), exif.byteOrder());
    if (std::memcmp(start.data(), "LEICA\0\0\0", 8) == 0)
        return Ifd(reader, offset + 8, int64_t(tiff), exif.byteOrder());
    return std::nullopt;
}

void readNotes(Info & info, const Ifd & notes)
{
    const std::string lens = optionalTag([&]() { return notes.text(0x0051); });
    if (lens != "N/A" && lens != "NO-LENS")
        info.lens = lens;
    info.picture_style = optionalTag([&]() { return styleName(notes.value(0x0089)); });
    const uint16_t contrast = 0x0039, saturation = 0x0040, dynamic_range = 0x0079;
    info.tone_adjusted = anyOf({isChanged(notes, contrast), isChanged(notes, saturation), isChanged(notes, dynamic_range)});
}

/// The whole JPEG and the small one in its EXIF, which also has the capture data.
void readJpeg(Reader & reader, const Ifd & tags, Info & info)
{
    const uint64_t jpeg = tags.dataOffset(0x002E);
    addPreview(info, reader, jpeg, tags.count(0x002E));
    if (std::memcmp(reader.read(jpeg + 6, 4).data(), "Exif", 4) != 0)
        return;
    const uint64_t tiff = jpeg + 12;
    const Ifd ifd0 = Ifd::atHeader(reader, tiff);
    optionalTag([&]() {
        const Ifd small(reader, tiff + ifd0.next(), int64_t(tiff), ifd0.byteOrder());
        addPreview(info, reader, tiff + uint64_t(small.value(0x0201)), uint64_t(small.value(0x0202)));
        return true;
    });
    const Ifd exif(reader, tiff + uint64_t(ifd0.value(0x8769)), int64_t(tiff), ifd0.byteOrder());
    readCapture(info, exif);
    info.preview_colour_space = exifColourSpace(exif);
    if (const std::optional<Ifd> notes = openNotes(reader, exif, tiff))
        readNotes(info, *notes);
}
}

std::unique_ptr<Format> openRw2(Reader & reader, Info & info)
{
    if (std::memcmp(reader.read(0, 4).data(), "IIU\0", 4) != 0)
        return nullptr;
    const Ifd tags = Ifd::atHeader(reader, 0);
    info.make = tags.text(0x010F);
    info.model = tags.text(0x0110);
    info.orientation = int32_t(tags.value(0x0112, 1));

    auto rw2 = std::make_unique<Rw2>();
    const auto side = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(tags.value(tag), 0, 1 << 20)); };
    rw2->width = info.width = side(0x0002);
    rw2->height = info.height = side(0x0003);
    rw2->picture = info.crop = pictureArea(tags);
    chooseDecoder(*rw2, tags.value(0x002D));
    if (tags.value(0x000A) != 12)
        throw Error(Status::Unsupported, "Panasonic files with " + std::to_string(tags.value(0x000A)) + " bits are not supported");
    readPattern(info, tags);
    readLevels(info, tags);
    checkGeometry(info);
    rw2->offset = uint64_t(tags.value(0x0118));
    if (rw2->offset > reader.size() || rw2->size > reader.size() - rw2->offset)
        throw Error(Status::Corrupt, "truncated file");

    setWhiteBalance(info, double(tags.value(0x0024)), double(tags.value(0x0025)), double(tags.value(0x0026)));
    readPresets(info, tags);
    setListedMatrix(info);
    if (info.wb_presets.size() >= 2)
        info.xyz_to_camera.reset();
    optionalTag([&]() {
        readJpeg(reader, tags, info);
        return true;
    });
    return rw2;
}

}
