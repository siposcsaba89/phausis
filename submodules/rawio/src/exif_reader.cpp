#include "exif_reader.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "capture.h"
#include "failure.h"

namespace rawio
{
namespace
{
const std::string_view EXIF_START("Exif\0\0", 6);
const uint16_t TEXT = 2, SHORT = 3, LONG = 4, FRACTION = 5;
const uint8_t FIRST_APP_SEGMENT = 0xE1, START_OF_SCAN = 0xDA, END_OF_IMAGE = 0xD9;
const uint8_t FIRST_FRAME = 0xC0, LAST_FRAME = 0xCF;
const uint8_t NO_FRAMES[] = {0xC4, 0xC8, 0xCC};
const size_t BLOCK = 1 << 20;
const size_t MAX_FILE_SIZE = size_t(1) << 29;

[[noreturn]] void corrupt(const char * message)
{
    throw Failure(model::ErrorCode::Corrupt, message);
}

class Tiff
{
public:
    explicit Tiff(std::string_view data) : m_data(data)
    {
        m_big_endian = data.starts_with("MM");
        if ((!m_big_endian && !data.starts_with("II")) || number(2, 2) != 42)
            corrupt("the EXIF data is damaged");
    }

    uint32_t firstDirectory() const { return number(4, 4); }
    /// 0 when there is none.
    uint32_t nextDirectory(uint32_t directory) const
    {
        return number(size_t(directory) + 2 + size_t(number(directory, 2)) * 12, 4);
    }

    std::string text(uint32_t directory, uint16_t tag) const
    {
        const auto entry = find(directory, tag, TEXT);
        if (entry == 0)
            return {};
        const uint32_t count = number(entry + 4, 4);
        std::string_view value = bytes(count <= 4 ? entry + 8 : number(entry + 8, 4), count);
        value = value.substr(0, value.find('\0'));
        const size_t last = value.find_last_not_of(' ');
        return std::string(value.substr(0, last == value.npos ? 0 : last + 1));
    }

    uint32_t large(uint32_t directory, uint16_t tag) const
    {
        const auto entry = find(directory, tag, LONG);
        return entry == 0 ? 0 : number(entry + 8, 4);
    }

    uint32_t small(uint32_t directory, uint16_t tag) const
    {
        const auto entry = find(directory, tag, SHORT);
        return entry == 0 ? 0 : number(entry + 8, 2);
    }

    /// 0 when there is none.
    double fraction(uint32_t directory, uint16_t tag) const
    {
        const auto entry = find(directory, tag, FRACTION);
        if (entry == 0)
            return 0.0;
        const size_t place = number(entry + 8, 4);
        const uint32_t divisor = number(place + 4, 4);
        return divisor == 0 ? 0.0 : double(number(place, 4)) / divisor;
    }

    std::string_view bytes(size_t offset, size_t count) const
    {
        if (offset > m_data.size() || count > m_data.size() - offset)
            corrupt("the EXIF data is damaged");
        return m_data.substr(offset, count);
    }
private:

    uint32_t number(size_t offset, size_t size) const
    {
        const std::string_view data = bytes(offset, size);
        uint32_t result = 0;
        for (size_t i = 0; i < size; ++i)
            result = result << 8 | uint8_t(data[m_big_endian ? i : size - 1 - i]);
        return result;
    }

    /// The offset of the entry, 0 when there is none.
    size_t find(uint32_t directory, uint16_t tag, uint16_t type) const
    {
        const uint32_t count = number(directory, 2);
        for (uint32_t i = 0; i < count; ++i)
        {
            const size_t entry = size_t(directory) + 2 + size_t(i) * 12;
            if (number(entry, 2) == tag && number(entry + 2, 2) == type)
                return entry;
        }
        return 0;
    }

    std::string_view m_data;
    bool m_big_endian = false;
};

model::JpegInfo parseExif(std::string_view data)
{
    const Tiff tiff(data);
    const uint32_t root = tiff.firstDirectory();
    model::JpegInfo info;
    info.metadata.make = tiff.text(root, 0x010F);
    info.metadata.model = tiff.text(root, 0x0110);
    info.software = tiff.text(root, 0x0131);
    if (const uint32_t exif = tiff.large(root, 0x8769))
        info.metadata.capture_time = parseCaptureTime(tiff.text(exif, 0x9003), tiff.text(exif, 0x9011));
    return info;
}

color::Orientation orientationIn(const Tiff & tiff, uint32_t root)
{
    const uint32_t orientation = tiff.small(root, 0x0112);
    return orientation >= 1 && orientation <= 8 ? color::Orientation(orientation) : color::Orientation::Normal;
}

uint8_t readByte(std::FILE & file)
{
    const int value = std::fgetc(&file);
    if (value == EOF)
        corrupt("the JPEG is not complete");
    return uint8_t(value);
}
}

namespace
{
/// Calls the function with each segment before the image, until it returns true.
template <typename Function>
void readSegments(std::FILE & file, Function use)
{
    if (readByte(file) != 0xFF || readByte(file) != 0xD8)
        corrupt("this is not a JPEG");
    for (;;)
    {
        if (readByte(file) != 0xFF)
            corrupt("the JPEG is damaged");
        uint8_t marker = 0xFF;
        while (marker == 0xFF)
            marker = readByte(file);
        if (marker == START_OF_SCAN || marker == END_OF_IMAGE)
            return;
        const uint32_t high = readByte(file);
        const uint32_t length = high << 8 | readByte(file);
        if (length < 2)
            corrupt("the JPEG is damaged");
        std::string data(length - 2, '\0');
        if (std::fread(data.data(), 1, data.size(), &file) != data.size())
            corrupt("the JPEG is not complete");
        if (use(marker, data))
            return;
    }
}

bool isExif(uint8_t marker, std::string_view data)
{
    return marker == FIRST_APP_SEGMENT && data.starts_with(EXIF_START);
}

std::optional<std::string> readExif(std::FILE & file)
{
    std::optional<std::string> exif;
    readSegments(file, [&](uint8_t marker, const std::string & data) {
        if (isExif(marker, data))
            exif = data.substr(EXIF_START.size());
        return exif.has_value();
    });
    return exif;
}

void addExif(JpegHeader & header, std::string_view data)
{
    const Tiff tiff(data);
    const uint32_t root = tiff.firstDirectory();
    header.orientation = orientationIn(tiff, root);
    header.metadata = parseExif(data).metadata;
    const uint32_t exif = tiff.large(root, 0x8769);
    if (exif == 0)
        return;
    header.metadata.lens = tiff.text(exif, 0xA434);
    const uint32_t iso = tiff.small(exif, 0x8827), high_iso = tiff.large(exif, 0x8832);
    header.metadata.iso = checkedIso(iso == 0xFFFF && high_iso > 0 ? high_iso : iso);
    header.metadata.shutter_seconds = checkedShutter(tiff.fraction(exif, 0x829A));
    header.metadata.aperture = checkedAperture(tiff.fraction(exif, 0x829D));
    header.metadata.focal_length = checkedFocalLength(tiff.fraction(exif, 0x920A));
    if (const uint32_t other = tiff.large(exif, 0xA005))
        header.is_adobe_rgb = tiff.text(other, 0x0001) == "R03";
}

JpegThumbnail thumbnailIn(std::string_view exif)
{
    const Tiff tiff(exif);
    const uint32_t root = tiff.firstDirectory(), second = tiff.nextDirectory(root);
    JpegThumbnail result;
    result.orientation = orientationIn(tiff, root);
    if (second != 0)
    {
        const std::string_view jpeg = tiff.bytes(tiff.large(second, 0x0201), tiff.large(second, 0x0202));
        result.jpeg.assign(jpeg.begin(), jpeg.end());
    }
    return result;
}

}

std::vector<uint8_t> readAll(std::FILE & file)
{
    std::vector<uint8_t> data;
    std::rewind(&file);
    for (size_t count = 1; count > 0;)
    {
        const size_t size = data.size();
        data.resize(size + BLOCK);
        count = std::fread(data.data() + size, 1, BLOCK, &file);
        data.resize(size + count);
        if (data.size() > MAX_FILE_SIZE)
            throw Failure(model::ErrorCode::Unsupported, "the file is too large");
    }
    return data;
}

JpegHeader readJpegHeader(std::FILE & file)
{
    JpegHeader header;
    std::string exif;
    readSegments(file, [&](uint8_t marker, const std::string & data) {
        const auto side = [&](size_t at) { return int32_t(uint8_t(data[at])) << 8 | uint8_t(data[at + 1]); };
        if (exif.empty() && isExif(marker, data))
            exif = data.substr(EXIF_START.size());
        else if (marker >= FIRST_FRAME && marker <= LAST_FRAME && !std::ranges::contains(NO_FRAMES, marker) && data.size() > 4)
            header.size = {side(3), side(1)};
        return false;
    });
    if (header.size.width <= 0 || header.size.height <= 0)
        corrupt("the JPEG does not tell its size");
    try
    {
        if (!exif.empty())
            addExif(header, exif);
    }
    catch (const Failure &)
    {
        // The picture can be shown all the same, with what was read before the damage.
    }
    return header;
}

model::JpegInfo readJpegInfo(std::FILE & file)
{
    return readExif(file).transform(parseExif).value_or(model::JpegInfo());
}

JpegThumbnail readJpegThumbnail(std::FILE & file)
{
    JpegThumbnail result = readExif(file).transform(thumbnailIn).value_or(JpegThumbnail());
    if (result.jpeg.empty())
        result.jpeg = readAll(file);
    return result;
}
}
