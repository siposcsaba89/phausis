#pragma once

#include <cstdint>

namespace render
{
/// Raised with every change after which the same request gives another image. Stored images are kept under it.
inline constexpr int32_t IMAGE_VERSION = 23;
}
