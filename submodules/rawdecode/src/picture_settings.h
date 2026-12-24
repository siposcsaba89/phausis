#pragma once

#include "formats.h"

#include <initializer_list>

namespace rawdecode
{

/// All makers and the EXIF write sRGB as one number and Adobe RGB as the next one. Empty for other values.
std::optional<ColourSpace> colourSpace(const Ifd & ifd, uint16_t tag, int64_t srgb);
std::optional<ColourSpace> exifColourSpace(const Ifd & exif);

/// Whether the first value of the tag is another one than normal. Empty without the tag.
std::optional<bool> isChanged(const Ifd & ifd, uint16_t tag, int64_t normal = 0);
/// False only when all are known to be false.
std::optional<bool> anyOf(std::initializer_list<std::optional<bool>> settings);

/// Colour space and tone options.
void readCanonSettings(Info & info, const Ifd & notes, const Ifd & exif);

}
