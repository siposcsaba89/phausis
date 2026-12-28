#include "formats.h"
#include "picture_settings.h"
#include "raf_compressed.h"
#include "unpack.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
const uint64_t HEADER_SIZE = 148;
const uint64_t MOST_RECORD_BYTES = 1 << 20;
const uint32_t MOST_RECORDS = 1024;

struct Block
{
    uint64_t offset = 0;
    uint64_t size = 0;
};

struct Header
{
    std::string model;
    Block jpeg, records, sensor, second_sensor;
    uint32_t compression = 0;
};

enum class Packing
{
    Words,
    LowBitsFirst,
    TurnedWords /// highest bits first in words of 32 bits, whose bytes are in turned order
};

class Raf : public Format
{
public:
    int bits = 0;
    Packing packing = Packing::Words;
    Block samples;
    size_t count = 0;
    std::optional<raf::Compression> compression;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        std::vector<uint8_t> data = reader.read(samples.offset, samples.size);
        if (compression)
            return raf::decodeCompressed(*compression, data, mosaic);
        const std::span<uint16_t> out(mosaic, count);
        switch (packing)
        {
        case Packing::Words: return unpackWords(data.data(), ByteOrder::Little, out);
        case Packing::LowBitsFirst: return unpackBits<BitOrder::LowFirst>(data, bits, out);
        case Packing::TurnedWords:
            for (size_t i = 0; i + 4 <= data.size(); i += 4)
                std::reverse(data.begin() + ptrdiff_t(i), data.begin() + ptrdiff_t(i + 4));
            return unpackBits<BitOrder::HighFirst>(data, bits, out);
        }
    }
};

/// Values that are stored beside the TIFF directories, in big endian.
class Records
{
public:
    Records(Reader & reader, const Block & block)
    {
        const std::vector<uint8_t> data = reader.read(block.offset, std::min(block.size, MOST_RECORD_BYTES));
        if (data.size() < 4)
            throw Error(Status::Corrupt, "invalid records of a RAF");
        const uint32_t count = std::min(u32(data.data(), ByteOrder::Big), MOST_RECORDS);
        size_t at = 4;
        for (uint32_t i = 0; i < count && data.size() - at >= 4; ++i)
        {
            const uint16_t tag = u16(&data[at], ByteOrder::Big);
            const size_t size = u16(&data[at + 2], ByteOrder::Big);
            at += 4;
            if (size > data.size() - at)
                break;
            m_records[tag].assign(data.begin() + ptrdiff_t(at), data.begin() + ptrdiff_t(at + size));
            at += size;
        }
    }

    bool has(uint16_t tag) const { return m_records.contains(tag); }
    const std::vector<uint8_t> & bytes(uint16_t tag, size_t least) const
    {
        const auto found = m_records.find(tag);
        if (found == m_records.end() || found->second.size() < least)
            throw Error(Status::Corrupt, "missing record " + std::to_string(tag) + " of a RAF");
        return found->second;
    }
    std::pair<uint16_t, uint16_t> words(uint16_t tag) const
    {
        const uint8_t * p = bytes(tag, 4).data();
        return {u16(p, ByteOrder::Big), u16(p + 2, ByteOrder::Big)};
    }

private:
    std::map<uint16_t, std::vector<uint8_t>> m_records;
};

Header readHeader(Reader & reader)
{
    const std::vector<uint8_t> data = reader.read(0, HEADER_SIZE);
    const auto number = [&](size_t at) { return u32(&data[at], ByteOrder::Big); };
    const auto block = [&](size_t at) { return Block{number(at), number(at + 4)}; };
    Header header;
    const auto name = std::span(data).subspan(28, 32);
    header.model.assign(name.begin(), std::ranges::find(name, uint8_t(0)));
    header.model.erase(header.model.find_last_not_of(' ') + 1);
    header.jpeg = block(84);
    header.records = block(92);
    header.sensor = block(100);
    header.compression = number(108);
    header.second_sensor = block(128);
    return header;
}

void checkSensorKind(Reader & reader, const Header & header, const Records & records)
{
    const std::vector<uint8_t> start = reader.read(header.sensor.offset, 4);
    const bool has_directories = std::memcmp(start.data(), "II*\0", 4) == 0;
    const uint8_t is_turned = 0x80;
    if (!has_directories || (records.has(0x0130) && records.bytes(0x0130, 4)[0] & is_turned))
        throw Error(Status::Unsupported, "the Super CCD sensor of the " + header.model + " is not supported");
    if (header.second_sensor.offset)
        throw Error(Status::Unsupported, "the EXR sensor of the " + header.model + " is not supported");
}

void readPattern(Info & info, const Records & records)
{
    const std::vector<uint8_t> & layout = records.bytes(0x0130, 4);
    const uint8_t xtrans_layout = 0x0C;
    if (layout[0] == xtrans_layout)
    {
        const std::vector<uint8_t> & table = records.bytes(0x0131, 36);
        info.cfa_size = 6;
        std::copy_n(table.rbegin() + ptrdiff_t(table.size() - 36), 36, info.cfa.begin());
        return;
    }
    const std::array<uint8_t, 4> blue_green_red_green{2, 1, 0, 1};
    std::array<uint8_t, 4> pattern;
    std::ranges::transform(std::span(layout).first(4), pattern.begin(), [&](uint8_t site) { return blue_green_red_green[site & 3]; });
    setBayerPattern(info, pattern);
}

Rect pictureArea(const Records & records)
{
    const auto [top, left] = records.words(0x0110);
    const auto [height, width] = records.words(0x0111);
    return {left, top, width, height};
}

void readSamples(Reader & reader, const Header & header, const Ifd & tags, const Info & info, Raf & raf)
{
    raf.samples = {header.sensor.offset + uint64_t(tags.value(0xF007)), uint64_t(tags.value(0xF008))};
    if (raf.samples.offset > reader.size() || raf.samples.size > reader.size() - raf.samples.offset || raf.samples.size < 4)
        throw Error(Status::Corrupt, "truncated file");
    raf.count = size_t(info.width) * size_t(info.height);
    raf.compression = raf::readCompression(reader.read(raf.samples.offset, std::min<uint64_t>(raf.samples.size, raf::COMPRESSION_HEADER_SIZE)));
    if (raf.compression)
        return raf::checkCompression(*raf.compression, info, raf.bits, raf.samples.size);
    if (header.compression)
        throw Error(Status::Unsupported, "this compression of RAF files is not supported");
    if (raf.samples.size >= uint64_t(raf.count) * 2)
        raf.packing = Packing::Words;
    else if (raf.samples.size * 8 >= uint64_t(raf.count) * uint64_t(raf.bits))
        raf.packing = tags.value(0xF006, 0) == 1 ? Packing::TurnedWords : Packing::LowBitsFirst;
    else
        throw Error(Status::Corrupt, "too few samples in a RAF");
}

void readLevels(Info & info, const Ifd & tags)
{
    const std::vector<int64_t> black = tags.values(0xF00A);
    if (info.cfa_size == 2 && black.size() == 4)
        setBayerBlack(info, {float(black[0]), float(black[1]), float(black[2]), float(black[3])});
    else if (info.cfa_size == 6 && black.size() == 36)
        std::ranges::transform(black, info.black.begin(), [](int64_t v) { return float(v); });
    else
    {
        double sum = 0.0;
        for (const int64_t value : black)
            sum += double(value);
        info.black.fill(float(sum / double(black.size())));
    }
    const std::vector<int64_t> balance = tags.values(0xF00E, 3);
    setWhiteBalance(info, double(balance[1]), double(balance[0]), double(balance[2]));
}

/// Groups of green, red, blue and the EXIF number of the light.
void readPresets(Info & info, const Ifd & tags)
{
    const std::vector<int64_t> values = optionalTag([&]() { return tags.values(0xF00C, 4); });
    for (size_t i = 0; i + 4 <= values.size(); i += 4)
        for (const auto & [light, temperature] : {std::pair<int64_t, float>{17, 2856.0f}, {21, 6504.0f}})
            if (values[i + 3] == light)
                addPreset(info, temperature, double(values[i + 1]), double(values[i]), double(values[i + 2]));
}

/// The bias counts from 0, but most cameras store -0.72 for a photo without extended range or raised ISO. DR200 adds -1, DR400 -2.
void readBaselineExposure(Info & info, const Records & records)
{
    const float normal_bias = -0.72f;
    if (!records.has(0x9650))
        return;
    const auto [stops, divisor] = records.words(0x9650);
    const float most_stops = 6.0f;
    if (divisor)
        info.baseline_exposure = std::clamp(normal_bias - float(int16_t(stops)) / float(int16_t(divisor)), -most_stops, most_stops);
}

std::string filmName(int64_t film)
{
    switch (film)
    {
    case 0x000: return "Provia";
    case 0x100: case 0x110: case 0x130: case 0x300: return "Portrait";
    case 0x120: return "Astia";
    case 0x200: case 0x400: return "Velvia";
    case 0x500: return "Pro Neg. Std";
    case 0x501: return "Pro Neg. Hi";
    case 0x600: return "Classic Chrome";
    case 0x700: return "Eterna";
    case 0x800: return "Classic Negative";
    case 0x900: return "Eterna Bleach Bypass";
    case 0xA00: return "Nostalgic Neg.";
    case 0xB00: return "Reala ACE";
    default: return {};
    }
}

std::string readFilm(Reader & reader, const Ifd & exif)
{
    const uint64_t notes = exif.dataOffset(0x927C);
    const std::vector<uint8_t> start = reader.read(notes, 12);
    if (std::memcmp(start.data(), "FUJIFILM", 8) != 0)
        return {};
    return filmName(Ifd(reader, notes + u32(&start[8]), int64_t(notes)).value(0x1401));
}

/// The whole JPEG and the small one in its EXIF, which also has the capture data.
void readJpeg(Reader & reader, const Block & jpeg, Info & info)
{
    addPreview(info, reader, jpeg.offset, jpeg.size);
    const uint64_t tiff = jpeg.offset + 12;
    if (std::memcmp(reader.read(jpeg.offset + 6, 4).data(), "Exif", 4) != 0)
        throw Error(Status::Corrupt, "a RAF without EXIF");
    const Ifd ifd0 = Ifd::atHeader(reader, tiff);
    info.make = ifd0.text(0x010F);
    if (std::string model = ifd0.text(0x0110); !model.empty())
        info.model = std::move(model);
    info.orientation = int32_t(ifd0.value(0x0112, 1));
    optionalTag([&]() {
        const Ifd small(reader, tiff + ifd0.next(), int64_t(tiff), ifd0.byteOrder());
        addPreview(info, reader, tiff + uint64_t(small.value(0x0201)), uint64_t(small.value(0x0202)));
        return true;
    });
    const Ifd exif(reader, tiff + uint64_t(ifd0.value(0x8769)), int64_t(tiff), ifd0.byteOrder());
    readCapture(info, exif);
    info.preview_colour_space = exifColourSpace(exif);
    info.lens = optionalTag([&]() { return exif.text(0xA434); });
    info.picture_style = optionalTag([&]() { return readFilm(reader, exif); });
}
}

std::unique_ptr<Format> openRaf(Reader & reader, Info & info)
{
    const std::string_view magic = "FUJIFILMCCD-RAW ";
    if (reader.size() < HEADER_SIZE || std::memcmp(reader.read(0, magic.size()).data(), magic.data(), magic.size()) != 0)
        return nullptr;
    const Header header = readHeader(reader);
    const Records records(reader, header.records);
    checkSensorKind(reader, header, records);
    const Ifd root = Ifd::atHeader(reader, header.sensor.offset);
    const Ifd tags(reader, header.sensor.offset + uint64_t(root.value(0xF000)), int64_t(header.sensor.offset));

    auto raf = std::make_unique<Raf>();
    const auto side = [&](uint16_t tag) { return int32_t(std::clamp<int64_t>(tags.value(tag), 0, 1 << 20)); };
    info.width = side(0xF001);
    info.height = side(0xF002);
    raf->bits = int(tags.value(0xF003));
    if (raf->bits != 12 && raf->bits != 14 && raf->bits != 16)
        throw Error(Status::Unsupported, "RAF with " + std::to_string(raf->bits) + " bits");
    info.white = float((1 << raf->bits) - 1);
    info.crop = pictureArea(records);
    readPattern(info, records);
    readLevels(info, tags);
    checkGeometry(info);
    readSamples(reader, header, tags, info, *raf);

    readPresets(info, tags);
    readBaselineExposure(info, records);
    info.model = header.model;
    readJpeg(reader, header.jpeg, info);
    setListedMatrix(info);
    if (info.wb_presets.size() >= 2)
        info.xyz_to_camera.reset();
    return raf;
}

}
