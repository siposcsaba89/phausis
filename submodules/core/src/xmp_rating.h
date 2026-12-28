#pragma once

#include <optional>
#include <string_view>
#include <model/error.h>

namespace core
{
/// The property xmp:Rating of an XMP file: 0 to 5 stars, or -1 for a rejected photo. Empty when it is missing or has another
/// value. A damaged file gives Corrupt, also when the damage is behind the rating.
model::Result<std::optional<int>> readXmpRating(std::string_view file);
}
