#include "exif.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <model/program_name.h>

namespace rawio
{
namespace
{
const uint16_t EXIF_POINTER = 0x8769;
const uint32_t MAX_SHORT = 0xFFFF;
const uint16_t OTHER_COLOURS = 0xFFFF; /// "uncalibrated", the profile says which

void addTime(Directory & exif, const model::CaptureTime & time)
{
    const auto day = std::chrono::floor<std::chrono::days>(time.local);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss clock(time.local - day);
    exif.text(0x9003, std::format("{:04}:{:02}:{:02} {:02}:{:02}:{:02}", int(date.year()), unsigned(date.month()),
        unsigned(date.day()), clock.hours().count(), clock.minutes().count(), clock.seconds().count()));
    if (time.utc_offset)
    {
        const int minutes = int(time.utc_offset->count());
        exif.text(0x9011, std::format("{}{:02}:{:02}", minutes < 0 ? '-' : '+', std::abs(minutes) / 60,
            std::abs(minutes) % 60));
    }
}

void addIso(Directory & exif, uint32_t iso)
{
    const uint16_t recommended_exposure_index = 2;
    exif.number16(0x8827, std::min(iso, MAX_SHORT));
    if (iso < MAX_SHORT)
        return;
    exif.number16(0x8830, recommended_exposure_index);
    exif.number32(0x8832, iso);
}

Bytes makeTiff(const model::Metadata & metadata, model::Size size, std::optional<color::OutputSpace> colours)
{
    Directory root;
    addCamera(root, metadata);
    Bytes tiff = startTiff();
    appendWithExif(tiff, root, metadata, size, colours);
    return tiff;
}
}

void addCamera(Directory & root, const model::Metadata & metadata)
{
    root.text(0x010F, metadata.make);
    root.text(0x0110, metadata.model);
    root.number16(0x0112, 1);
    root.text(0x0131, model::PROGRAM_NAME);
}

void appendWithExif(Bytes & tiff, Directory & root, const model::Metadata & metadata, model::Size size, std::optional<color::OutputSpace> colours)
{
    Directory exif;
    exif.version(0x9000, "0232");
    exif.number32(0xA002, uint32_t(size.width));
    exif.number32(0xA003, uint32_t(size.height));
    if (colours)
        exif.number16(0xA001, *colours == color::OutputSpace::Srgb ? 1 : OTHER_COLOURS);
    if (metadata.capture_time)
        addTime(exif, *metadata.capture_time);
    if (metadata.iso && *metadata.iso > 0)
        addIso(exif, uint32_t(*metadata.iso));
    exif.fraction(0x829A, metadata.shutter_seconds);
    exif.fraction(0x829D, metadata.aperture);
    exif.fraction(0x920A, metadata.focal_length);
    exif.text(0xA434, metadata.lens);

    root.number32(EXIF_POINTER, 0);
    root.number32(EXIF_POINTER, uint32_t(tiff.size()) + root.size());
    root.appendTo(tiff);
    exif.appendTo(tiff);
}

void insertExif(std::vector<std::byte> & jpeg, const model::Metadata & metadata, model::Size size, std::optional<color::OutputSpace> colours)
{
    const Bytes tiff = makeTiff(metadata, size, colours);
    const size_t length = 2 + 6 + tiff.size();
    Bytes segment = {0xFF, 0xE1, uint8_t(length >> 8), uint8_t(length), 'E', 'x', 'i', 'f', 0, 0};
    segment.insert(segment.end(), tiff.begin(), tiff.end());

    size_t at = 2;
    const auto byte = [&](size_t i) { return std::to_integer<size_t>(jpeg[i]); };
    if (jpeg.size() > 6 && byte(2) == 0xFF && byte(3) == 0xE0)
        at = std::min(jpeg.size(), 4 + (byte(4) << 8 | byte(5)));
    const std::byte * begin = reinterpret_cast<const std::byte *>(segment.data());
    jpeg.insert(jpeg.begin() + ptrdiff_t(at), begin, begin + segment.size());
}
}
