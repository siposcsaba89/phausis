#include "camera_matrices.h"
#include "formats.h"
#include "picture_settings.h"
#include "rw2_packed.h"
#include "rw2_stripes.h"
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
#include "rw2_differences.h"
#endif

#include <algorithm>
#include <cstring>
#include <functional>

namespace rawdecode
{

namespace
{
class Rw2 : public Format
{
public:
    std::function<void(Reader & reader, uint16_t * mosaic)> decoder;

    void decode(Reader & reader, uint16_t * mosaic) const override { decoder(reader, mosaic); }
};

using BlockDecoder = void (*)(const rw2::Layout & layout, std::span<const uint8_t> data, uint16_t * mosaic);

/// For samples in blocks of 16 bytes, which lie at one place of the file.
std::function<void(Reader &, uint16_t *)> readBlocks(const Ifd & tags, const rw2::Layout & layout, int samples_of_a_block, uint64_t size,
    BlockDecoder decode, uint64_t file_size)
{
    const uint64_t offset = uint64_t(tags.value(0x0118));
    if (layout.width % samples_of_a_block)
        throw Error(Status::Corrupt, "invalid width of a Panasonic file");
    if (offset > file_size || size > file_size - offset)
        throw Error(Status::Corrupt, "truncated file");
    return [=](Reader & reader, uint16_t * mosaic) { decode(layout, reader.read(offset, size), mosaic); };
}

/// Throws when this program cannot read such samples.
std::function<void(Reader &, uint16_t *)> chooseDecoder(const Ifd & tags, const rw2::Layout & layout, int64_t raw_format, uint64_t file_size)
{
    const std::string kind = "RawFormat " + std::to_string(raw_format) + " with " + std::to_string(layout.bits) + " bits";
    const bool has_12_bits = layout.bits == 12, has_12_or_14_bits = has_12_bits || layout.bits == 14;
    if (raw_format == 5 && has_12_or_14_bits)
    {
        const int samples = rw2::packedSamples(layout.bits);
        return readBlocks(tags, layout, samples, rw2::sectionsSize(layout, samples), rw2::decodePacked, file_size);
    }
    if (raw_format == 8)
        return [stripes = rw2::readStripes(tags, layout, file_size), layout](Reader & reader, uint16_t * mosaic) {
            rw2::decodeStripes(stripes, layout, reader, mosaic);
        };
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
    if (raw_format == 4 && has_12_bits)
        return readBlocks(tags, layout, rw2::DIFFERENCE_SAMPLES, rw2::sectionsSize(layout, rw2::DIFFERENCE_SAMPLES), rw2::decodeDifferences, file_size);
    if (raw_format == 6 && has_12_or_14_bits)
    {
        const int samples = rw2::wideDifferenceSamples(layout.bits);
        return readBlocks(tags, layout, samples, rw2::blocksSize(layout, samples), rw2::decodeWideDifferences, file_size);
    }
#else
    if (raw_format == 4 || raw_format == 6)
        throw Error(Status::Unsupported, "this build of the program leaves out the compression of this Panasonic file (" + kind + ")");
#endif
    throw Error(Status::Unsupported, "Panasonic files of the kind " + kind + " are not supported");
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

/// The coder of RawFormat 4 and 6 adds 15. Its samples still have that in RawFormat 4, but the tags of the black level never do.
void readLevels(Info & info, const Ifd & tags, int bits, int64_t raw_format)
{
    const float offset = 15.0f;
    const auto black = [&](uint16_t tag) { return float(tags.value(tag)) + (raw_format == 4 ? offset : 0.0f); };
    const std::array<float, 3> of_colours{black(0x001C), black(0x001D), black(0x001E)};
    std::ranges::transform(std::span(info.cfa).first(4), info.black.begin(), [&](uint8_t colour) { return of_colours[colour]; });
    const CameraMatrix * listed = findCameraMatrix(info.model);
    info.white = listed && listed->white ? float(listed->white) : float((1 << bits) - 1) - (raw_format == 6 ? offset : 0.0f);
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

/// Sixteen words, with checksums at both ends. Checked by comparing photos of 18 cameras with their JPEGs.
std::optional<LensDistortion> readDistortion(const Ifd & tags)
{
    const std::vector<uint8_t> data = tags.bytes(0x0119, 32);
    const auto word = [&](size_t i) { return int16_t(u16(&data[i * 2], tags.byteOrder())); };
    const auto share = [&](size_t i) { return word(i) / 32768.0; };
    const bool is_on = (word(7) & 15) == 1;
    if (!is_on || word(12) <= 0 || share(5) <= -0.5)
        return std::nullopt;
    return LensDistortion{.unit = double(word(12)), .scale = 1.0 / (1.0 + share(5)), .terms = {share(8), share(4), share(11)}};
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
    info.width = side(0x0002);
    info.height = side(0x0003);
    info.crop = pictureArea(tags);
    const int64_t raw_format = tags.value(0x002D);
    const int bits = int(tags.value(0x000A));
    if (bits != 12 && bits != 14 && bits != 16)
        throw Error(Status::Unsupported, "Panasonic files with " + std::to_string(bits) + " bits are not supported");
    readPattern(info, tags);
    readLevels(info, tags, bits, raw_format);
    checkGeometry(info);
    rw2->decoder = chooseDecoder(tags, {info.width, info.height, bits, info.crop}, raw_format, reader.size());

    setWhiteBalance(info, double(tags.value(0x0024)), double(tags.value(0x0025)), double(tags.value(0x0026)));
    readPresets(info, tags);
    info.distortion = optionalTag([&]() { return readDistortion(tags); });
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
