#pragma once

#include <functional>
#include "formats.h"

namespace rawdecode
{

/// White balance, black and white level from the maker notes of a CR2, and the listed matrix of the camera.
/// The bits of a sample are only asked for when the layout needs them, because they are in another part of the file.
void readCr2ColourData(const Ifd & notes, const std::function<int()> & sample_bits, Info & info);

}
