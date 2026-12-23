#pragma once

#include <cstdint>
#include <vector>

namespace rawio
{
/// An ICC profile of version 2 for sRGB, calculated here and not copied from anywhere.
std::vector<uint8_t> srgbProfile();
}
