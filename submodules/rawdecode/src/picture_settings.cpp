#include "picture_settings.h"

#include <algorithm>

namespace rawdecode
{

std::optional<ColourSpace> colourSpace(const Ifd & ifd, uint16_t tag, int64_t srgb)
{
    return optionalTag([&]() -> std::optional<ColourSpace> {
        const int64_t value = ifd.value(tag);
        if (value != srgb && value != srgb + 1)
            return std::nullopt;
        return value == srgb ? ColourSpace::Srgb : ColourSpace::AdobeRgb;
    });
}

std::optional<ColourSpace> exifColourSpace(const Ifd & exif)
{
    return colourSpace(exif, 0xA001, 1);
}

std::optional<bool> isChanged(const Ifd & ifd, uint16_t tag, int64_t normal)
{
    return optionalTag([&]() { return std::optional<bool>(ifd.value(tag) != normal); });
}

std::optional<bool> anyOf(std::initializer_list<std::optional<bool>> settings)
{
    if (std::ranges::find(settings, std::optional<bool>(true)) != settings.end())
        return true;
    if (std::ranges::find(settings, std::optional<bool>()) != settings.end())
        return std::nullopt;
    return false;
}

void readCanonSettings(Info & info, const Ifd & notes, const Ifd & exif)
{
    info.preview_colour_space = notes.has(0x00B4) ? colourSpace(notes, 0x00B4, 1) : exifColourSpace(exif);

    const auto option = [&](size_t place, int64_t off) {
        return optionalTag([&]() { return std::optional<bool>(notes.values(0x4018, place + 1)[place] != off); });
    };
    const std::optional<bool> lighting_optimizer = option(2, 3);
    const std::optional<bool> highlight_priority = option(3, 0);
    info.tone_adjusted = anyOf({lighting_optimizer, highlight_priority});
}

}
