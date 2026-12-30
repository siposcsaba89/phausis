#pragma once

#include <cstdint>
#include <vector>
#include <color/output_space.h>

namespace rawio
{
/// An ICC profile of version 2 for sRGB, calculated here and not copied from anywhere.
std::vector<uint8_t> srgbProfile();
std::vector<uint8_t> iccProfile(color::OutputSpace space);
}
