#pragma once

#include <memory>
#include <dng_negative.h>
#include <color/gain_map.h>

namespace rawio
{
/// ProfileGainTableMap. Its brightness is the one after this exposure, in stops. Null when the file has none that can be used.
std::shared_ptr<const color::GainTable> readGainTable(const dng_negative & negative, float exposure);
}
