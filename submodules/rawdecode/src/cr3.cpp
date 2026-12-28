#include <algorithm>
#include <optional>
#include <string_view>
#include "crx.h"
#include "formats.h"
#include "picture_settings.h"

namespace rawdecode
{

namespace
{
const std::array<uint8_t, 4> METADATA_ID{0x85, 0xC0, 0xB6, 0x87};
const std::array<uint8_t, 4> PREVIEW_ID{0xEA, 0xF4, 0x2B, 0x5E};
const size_t MAX_BOXES = 256;
const uint64_t MAX_TABLE = 1 << 16;

uint32_t big32(const uint8_t * p) { return u32(p, ByteOrder::Big); }

struct Box
{
    std::string type;
    std::array<uint8_t, 4> id{}; /// the start of the long name of a box with the type uuid
    uint64_t offset = 0; /// of the content
    uint64_t size = 0;
};

std::vector<Box> readBoxes(Reader & reader, uint64_t offset, uint64_t size)
{
    std::vector<Box> boxes;
    const uint64_t end = offset + size;
    while (end - offset >= 8 && boxes.size() < MAX_BOXES)
    {
        const std::vector<uint8_t> head = reader.read(offset, 8);
        Box box;
        box.type.assign(head.begin() + 4, head.end());
        uint64_t length = big32(&head[0]);
        uint64_t head_size = 8;
        if (length == 1)
        {
            const std::vector<uint8_t> large = reader.read(offset + 8, 8);
            length = uint64_t(big32(&large[0])) << 32 | big32(&large[4]);
            head_size = 16;
        }
        else if (length == 0)
            length = end - offset;
        const bool is_named = box.type == "uuid";
        if (is_named)
            head_size += 16;
        if (length < head_size || length > end - offset)
            throw Error(Status::Corrupt, "truncated file");
        if (is_named)
            std::ranges::copy(reader.read(offset + head_size - 16, 4), box.id.begin());
        box.offset = offset + head_size;
        box.size = length - head_size;
        boxes.push_back(box);
        offset += length;
    }
    return boxes;
}

std::vector<Box> readBoxes(Reader & reader, const Box & box)
{
    return readBoxes(reader, box.offset, box.size);
}

const Box * find(const std::vector<Box> & boxes, std::string_view type)
{
    const auto found = std::ranges::find(boxes, type, &Box::type);
    return found == boxes.end() ? nullptr : &*found;
}

const Box * find(const std::vector<Box> & boxes, const std::array<uint8_t, 4> & id)
{
    const auto found = std::ranges::find(boxes, id, &Box::id);
    return found == boxes.end() ? nullptr : &*found;
}

/// The first image or record in a track of the file.
struct Track
{
    std::string kind;
    std::vector<uint8_t> description;
    uint64_t offset = 0;
    uint64_t size = 0;
};

std::optional<Track> readTrack(Reader & reader, const Box & box)
{
    std::vector<Box> boxes = readBoxes(reader, box);
    for (const std::string_view type : {"mdia", "minf", "stbl"})
    {
        const Box * inner = find(boxes, type);
        if (!inner)
            return std::nullopt;
        boxes = readBoxes(reader, *inner);
    }
    const auto content = [&](std::string_view type, uint64_t smallest) {
        const Box * found = find(boxes, type);
        return found && found->size >= smallest ? reader.read(found->offset, std::min(found->size, MAX_TABLE)) :
            std::vector<uint8_t>();
    };
    Track track;
    track.description = content("stsd", 16);
    const std::vector<uint8_t> offsets = content("co64", 16);
    const std::vector<uint8_t> sizes = content("stsz", 12);
    if (track.description.empty() || offsets.empty() || sizes.empty())
        return std::nullopt;
    track.kind.assign(track.description.begin() + 12, track.description.begin() + 16);
    track.offset = uint64_t(big32(&offsets[8])) << 32 | big32(&offsets[12]);
    track.size = big32(&sizes[4]);
    if (track.size == 0 && sizes.size() >= 16)
        track.size = big32(&sizes[12]);
    if (track.offset > reader.size() || track.size > reader.size() - track.offset)
        throw Error(Status::Corrupt, "truncated file");
    return track;
}

/// Where the box CMP1 is in the description of a track with raw data. Empty for a JPEG.
std::span<const uint8_t> rawDescription(const Track & track)
{
    const std::string_view name = "CMP1";
    const auto found = std::search(track.description.begin(), track.description.end(), name.begin(), name.end());
    return found == track.description.end() ? std::span<const uint8_t>() :
        std::span<const uint8_t>(found + ptrdiff_t(name.size()), track.description.end());
}

/// Positions in Canon's ColorData array.
struct ColorDataLayout
{
    size_t as_shot;
    size_t presets;
    size_t black;
};

const size_t SATURATION = 5; /// behind the black levels, and without the black level in it
const float LARGEST_VALUE = 16383.0f;
const size_t PRESET_COUNT = 15;
const size_t PRESET_STRIDE = 4;

std::optional<ColorDataLayout> layoutOf(size_t count, int64_t version)
{
    const int64_t first_with_more_presets = 64;
    switch (count)
    {
    case 1816:
    case 1820:
    case 1824: return ColorDataLayout{0x47, 0x47 + 0xC3, 0x47 + 0x2D1};
    case 1770:
    case 2024:
    case 3656: return ColorDataLayout{0x55, 0x55 + 0xC3, 0x55 + 0x2D1};
    case 3778:
    case 3973:
    case 4528:
        return version >= first_with_more_presets ? ColorDataLayout{0x69, 0x69 + 0xD7, 0x69 + 0x227} :
            ColorDataLayout{0x69, 0x69 + 0xC3, 0x69 + 0x213};
    default: return std::nullopt;
    }
}

void readColorData(const Ifd & notes, Info & info)
{
    const std::vector<int64_t> v = notes.values(0x4001);
    const std::optional<ColorDataLayout> layout = layoutOf(v.size(), v[0]);
    if (!layout)
        throw Error(Status::Unsupported, "unknown colour data layout (" + std::to_string(v.size()) + ") of " + info.model);
    const int64_t * balance = &v[layout->as_shot];
    setWhiteBalance(info, double(balance[0]), (balance[1] + balance[2]) / 2.0, double(balance[3]));
    for (size_t i = 0; i < PRESET_COUNT; ++i)
    {
        const int64_t * p = &v[layout->presets + i * PRESET_STRIDE];
        if (p[1] > 0 && p[2] > 0 && p[3] >= 2000 && p[3] <= 12000)
            addPreset(info, float(p[3]), 1024.0 / double(p[1]), 1.0, 1024.0 / double(p[2]));
    }
    const int64_t * black = &v[layout->black];
    setBayerBlack(info, {float(black[0]), float(black[1]), float(black[2]), float(black[3])});
    info.white = std::min(float(black[0]) + float(black[SATURATION]), LARGEST_VALUE);
}

/// The colour data are in one of the maker notes in the records of this track.
void readMetadataTrack(Reader & reader, const Track & track, Info & info)
{
    const uint64_t end = track.offset + track.size;
    for (uint64_t at = track.offset; end - at >= 12;)
    {
        const std::vector<uint8_t> head = reader.read(at, 6);
        const uint64_t size = u32(&head[0]);
        const uint16_t type = u16(&head[4]);
        if (size < 12 || size > end - at)
            throw Error(Status::Corrupt, "damaged metadata");
        const uint64_t record_end = at + size;
        if (type >= 7 && type <= 9)
            for (uint64_t part = at + 12; record_end - part >= 16;)
            {
                const std::vector<uint8_t> part_head = reader.read(part, 8);
                const uint64_t part_size = u32(&part_head[0]);
                if (part_size < 8 || part_size > record_end - part)
                    break;
                if (u32(&part_head[4]) == 0x927C)
                    if (const Ifd notes = Ifd::atHeader(reader, part + 8); notes.has(0x4001))
                        return readColorData(notes, info);
                part += part_size;
            }
        at = record_end;
    }
    throw Error(Status::Unsupported, "no colour data in this CR3");
}

class Cr3 : public Format
{
public:
    CrxHeader header;
    uint64_t offset = 0;
    uint64_t size = 0;

    void decode(Reader & reader, uint16_t * mosaic) const override
    {
        decodeCrx(header, reader.read(offset, size), mosaic);
    }
};
}

std::unique_ptr<Format> openCr3(Reader & reader, Info & info)
{
    if (reader.size() < 16)
        return nullptr;
    const std::vector<uint8_t> magic = reader.read(4, 8);
    if (!std::ranges::equal(magic, std::string_view("ftypcrx ")))
        return nullptr;
    const std::vector<Box> boxes = readBoxes(reader, 0, reader.size());
    const Box * movie = find(boxes, "moov");
    if (!movie)
        throw Error(Status::Corrupt, "truncated file");
    const std::vector<Box> parts = readBoxes(reader, *movie);
    const Box * metadata = find(parts, METADATA_ID);
    if (!metadata)
        throw Error(Status::Unsupported, "no metadata in this CR3");
    const std::vector<Box> directories = readBoxes(reader, *metadata);
    const Box * main = find(directories, "CMT1");
    const Box * exif_box = find(directories, "CMT2");
    const Box * notes_box = find(directories, "CMT3");
    if (!main || !exif_box || !notes_box)
        throw Error(Status::Unsupported, "no metadata in this CR3");
    const Ifd ifd0 = Ifd::atHeader(reader, main->offset);
    const Ifd exif = Ifd::atHeader(reader, exif_box->offset);
    const Ifd notes = Ifd::atHeader(reader, notes_box->offset);
    info.make = ifd0.text(0x010F);
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    auto cr3 = std::make_unique<Cr3>();
    std::optional<Track> records;
    for (const Box & box : parts)
    {
        if (box.type != "trak")
            continue;
        const std::optional<Track> track = readTrack(reader, box);
        if (!track)
            continue;
        if (track->kind == "CTMD")
            records = track;
        if (track->kind != "CRAW")
            continue;
        const std::span<const uint8_t> description = rawDescription(*track);
        if (description.empty())
        {
            addPreview(info, reader, track->offset, track->size);
            continue;
        }
        const CrxHeader header = readCrxHeader(description);
        if (int64_t(header.width) * header.height <= int64_t(cr3->header.width) * cr3->header.height)
            continue;
        cr3->header = header;
        cr3->offset = track->offset;
        cr3->size = track->size;
    }
    if (!cr3->size)
        throw Error(Status::Unsupported, "no sensor data in this CR3");
    if (!records)
        throw Error(Status::Unsupported, "no colour data in this CR3");

    info.width = cr3->header.width;
    info.height = cr3->header.height;
    const std::array<uint8_t, 4> patterns[] = {{0, 1, 1, 2}, {1, 0, 2, 1}, {1, 2, 0, 1}, {2, 1, 1, 0}};
    setBayerPattern(info, patterns[cr3->header.cfa_layout]);
    const std::vector<int64_t> sensor = notes.values(0x00E0, 9);
    if (sensor[1] != info.width || sensor[2] != info.height)
        throw Error(Status::Unsupported, "unknown size of the sensor data");
    info.crop = {int32_t(sensor[5]), int32_t(sensor[6]), int32_t(sensor[7] - sensor[5] + 1),
        int32_t(sensor[8] - sensor[6] + 1)};
    readMetadataTrack(reader, *records, info);
    setListedMatrix(info);
    info.xyz_to_camera.reset();
    checkGeometry(info);

    readCapture(info, exif);
    info.lens = optionalTag([&]() { return exif.text(0xA434); });
    if (info.lens.empty())
        info.lens = optionalTag([&]() { return notes.text(0x0095); });
    info.picture_style = optionalTag([&]() { return canonStyleName(notes.values(0x00A0, 11)[10]); });
    readCanonSettings(info, notes, exif);

    if (const Box * preview = find(boxes, PREVIEW_ID))
    {
        const uint64_t start = 32;
        if (preview->size > start)
            addPreview(info, reader, preview->offset + start, preview->size - start);
    }
    if (const Box * thumbnail = find(directories, "THMB"); thumbnail && thumbnail->size > 16)
        addPreview(info, reader, thumbnail->offset + 16, thumbnail->size - 16);
    return cr3;
}

}
