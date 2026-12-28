#include "orf_samples.h"
#include "picture_settings.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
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

/// The maker note. Its parts are directories of their own.
class Notes
{
public:
    Notes(Reader & reader, const Ifd & exif) : m_reader(reader), m_order(exif.byteOrder())
    {
        const uint64_t maker = exif.dataOffset(0x927C);
        const std::vector<uint8_t> id = reader.read(maker, 16);
        size_t header = 0;
        if (std::memcmp(id.data(), "OLYMP\0", 6) == 0)
            header = 8;
        else if (std::memcmp(id.data(), "OLYMPUS", 7) == 0)
            header = 12;
        else if (std::memcmp(id.data(), "OM SYSTEM", 9) == 0)
            header = 16;
        else
            throw Error(Status::Unsupported, "unknown maker note layout");
        m_base = header == 8 ? 0 : int64_t(maker);
        m_main.emplace(reader, maker + header, m_base, m_order);
    }

    const Ifd & main() const { return *m_main; }
    bool has(uint16_t tag) const { return m_main->has(tag); }
    /// In older cameras the part is the value of the tag, otherwise its position is.
    Ifd part(uint16_t tag) const
    {
        const std::vector<int64_t> value = m_main->values(tag);
        return Ifd(m_reader, value.size() > 1 ? m_main->dataOffset(tag) : fromBase(value[0]), m_base, m_order);
    }
    uint64_t fromBase(int64_t position) const { return uint64_t(m_base + position); }

private:
    Reader & m_reader;
    ByteOrder m_order;
    int64_t m_base = 0;
    std::optional<Ifd> m_main;
};

void readData(const Ifd & ifd0, OrfSamples & orf, uint64_t file_size)
{
    const std::vector<int64_t> offsets = ifd0.values(0x0111), sizes = ifd0.values(0x0117);
    if (offsets.size() != sizes.size())
        throw Error(Status::Corrupt, "invalid positions of the ORF data");
    orf.offset = uint64_t(offsets[0]);
    bool is_in_one_part = true;
    for (size_t i = 0; i < sizes.size(); ++i)
    {
        is_in_one_part &= uint64_t(offsets[i]) == orf.offset + orf.size;
        orf.size += uint64_t(sizes[i]);
    }
    const uint64_t pixels = uint64_t(orf.width) * uint64_t(orf.height);
    const int64_t halves = 2;
    if (ifd0.value(0x0106, 0) == halves)
    {
        orf.packing = OrfPacking::Halves;
        orf.height += orf.height % 2;
        orf.odd_rows = uint64_t(offsets[offsets.size() / 2] - offsets[0]);
        if (orf.odd_rows > file_size || orf.odd_rows < pixels * 3 / 4)
            throw Error(Status::Corrupt, "invalid positions of the ORF data");
    }
    else if (!is_in_one_part)
        throw Error(Status::Unsupported, "ORF data in separate parts");
    else if (orf.size >= pixels * 2)
        orf.packing = OrfPacking::Words;
    else if (orf.size * 5 == pixels * 8 && orf.width % 10 == 0)
        orf.packing = OrfPacking::Groups;
    else if (orf.size * 2 == pixels * 3)
        orf.packing = OrfPacking::Packed;
    else if (orf.size * 2 > pixels * 3)
        throw Error(Status::Unsupported, "unknown packing of an ORF");
    if (orf.packing != OrfPacking::Compressed)
        orf.size = orf.leastBytes();
    if (orf.offset > file_size || orf.size > file_size - orf.offset || orf.size < orf.leastBytes())
        throw Error(Status::Corrupt, "truncated file");
}

void readFileMatrix(const Ifd & ifd, uint16_t tag, Info & info)
{
    std::vector<int64_t> matrix = ifd.values(tag, 9);
    for (int64_t & value : matrix)
        value = int16_t(value);
    setMakerMatrix(info, matrix);
}

void setBlack(const Ifd & ifd, uint16_t tag, Info & info)
{
    const std::vector<int64_t> black = ifd.values(tag, 4);
    setBayerBlack(info, {float(black[0]), float(black[1]), float(black[2]), float(black[3])});
}

const double UNITY = 256.0;

void readProcessing(const Ifd & proc, Info & info)
{
    const std::vector<int64_t> wb = proc.values(0x0100, 2);
    setWhiteBalance(info, double(wb[0]), UNITY, double(wb[1]));
    for (const PresetTag & p : PRESETS)
    {
        if (!proc.has(p.tag))
            continue;
        const std::vector<int64_t> v = proc.values(p.tag, 2);
        addPreset(info, p.temperature, double(v[0]), UNITY, double(v[1]));
    }
    if (proc.has(0x0200))
        readFileMatrix(proc, 0x0200, info);
    else
    {
        setListedMatrix(info);
        info.xyz_to_camera.reset();
    }
    setBlack(proc, 0x0600, info);
    info.crop = {int32_t(proc.value(0x0612)), int32_t(proc.value(0x0613)), int32_t(proc.value(0x0614)), int32_t(proc.value(0x0615))};
}

/// Of cameras before 2003 and of compact ones until 2008, which store no presets.
void readOldProcessing(const Ifd & notes, Info & info, int & bits)
{
    setWhiteBalance(info, double(notes.value(0x1017)), UNITY, double(notes.value(0x1018)));
    setBlack(notes, 0x1012, info);
    bits = int(notes.value(0x102C));
    if (bits < 10 || bits > 12)
        throw Error(Status::Unsupported, "ORF with " + std::to_string(bits) + " bits");
    setListedMatrix(info);
    if (notes.has(0x1011))
    {
        readFileMatrix(notes, 0x1011, info);
        info.approximate_colours = false;
    }
    const auto side = [&](uint16_t tag, int32_t whole) { return int32_t(std::clamp<int64_t>(notes.value(tag, whole), 0, whole)); };
    info.crop.width = side(0x102E, info.width);
    info.crop.height = side(0x102F, info.height);
    info.crop.x = (info.width - info.crop.width) / 4 * 2;
    info.crop.y = (info.height - info.crop.height) / 4 * 2;
}

std::optional<bool> hasOtherGradation(const Ifd & settings)
{
    return optionalTag([&]() -> std::optional<bool> {
        std::vector<int64_t> gradation = settings.values(0x050F, 3);
        for (int64_t & value : gradation)
            value = int16_t(value);
        const std::array normal{0, -1, 1};
        const std::array unknown{0, 0, 0};
        if (std::ranges::equal(std::span(gradation).first(3), unknown))
            return std::nullopt;
        const bool chosen_by_camera = gradation.size() > 3 && gradation[3] != 0;
        return chosen_by_camera || !std::ranges::equal(std::span(gradation).first(3), normal);
    });
}

void readPictureSettings(const Ifd & settings, Info & info)
{
    const uint16_t saturation = 0x0503, contrast = 0x0505, art_filter = 0x0529;
    info.picture_style = optionalTag([&]() { return modeName(settings.value(0x0520)); });
    info.tone_adjusted = anyOf({hasOtherGradation(settings), isChanged(settings, saturation), isChanged(settings, contrast)});
    info.has_creative_filter = isChanged(settings, art_filter);
    info.preview_colour_space = colourSpace(settings, 0x0507, 0);
}

void readPreviews(Reader & reader, const Notes & notes, Info & info)
{
    if (notes.has(0x2020))
    {
        const Ifd settings = notes.part(0x2020);
        if (settings.has(0x0101) && settings.has(0x0102))
            addPreview(info, reader, notes.fromBase(settings.value(0x0101)), uint64_t(settings.value(0x0102)));
    }
    const uint16_t small = 0x0100;
    if (info.previews.empty() && notes.has(small))
        addPreview(info, reader, notes.main().dataOffset(small), notes.main().bytes(small, 4).size());
}
}

std::unique_ptr<Format> openOrf(Reader & reader, Info & info)
{
    const std::vector<uint8_t> magic = reader.read(0, 8);
    const auto isMagic = [&](const char * text) { return std::memcmp(magic.data(), text, 4) == 0; };
    if (!isMagic("IIRO") && !isMagic("IIRS") && !isMagic("MMOR"))
        return nullptr;
    const ByteOrder order = magic[0] == 'M' ? ByteOrder::Big : ByteOrder::Little;
    const Ifd ifd0(reader, u32(&magic[4], order), 0, order);
    info.make = ifd0.text(0x010F);
    info.model = ifd0.text(0x0110);
    info.orientation = int32_t(ifd0.value(0x0112, 1));

    auto orf = std::make_unique<OrfSamples>();
    const int64_t width = ifd0.value(0x0100), height = ifd0.value(0x0101);
    if (width > 1 << 16 || height > 1 << 16)
        throw Error(Status::Corrupt, "invalid image size");
    orf->width = int32_t(width);
    orf->height = int32_t(height);
    orf->order = order;
    readData(ifd0, *orf, reader.size());
    info.width = orf->width;
    info.height = orf->height;

    const Ifd exif(reader, uint64_t(ifd0.value(0x8769)), 0, order);
    const Notes notes(reader, exif);
    readBayerPattern(info, exif);
    if (notes.has(0x2040))
        readProcessing(notes.part(0x2040), info);
    else
        readOldProcessing(notes.main(), info, orf->bits);
    info.white = float((1 << orf->bits) - 1);
    checkGeometry(info);

    readCapture(info, exif);
    info.lens = optionalTag([&]() { return exif.text(0xA434); });
    if (info.lens.empty())
        info.lens = optionalTag([&]() { return notes.part(0x2010).text(0x0203); });
    info.preview_colour_space = exifColourSpace(exif);
    optionalTag([&]() { readPictureSettings(notes.part(0x2020), info); });
    readPreviews(reader, notes, info);
    return orf;
}

}
