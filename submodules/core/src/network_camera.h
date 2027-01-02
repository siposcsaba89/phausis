#pragma once

#include <memory>
#include <string>
#include <core/import_places.h>

namespace core
{
/// Adds the Canon cameras that offer themselves to EOS Utility on the networks of this computer. They come last, because all others are
/// faster. The camera asks its owner once whether the computer may connect, and knows it again by the given text, which is only sent as
/// a hash.
std::shared_ptr<ImportPlaces> withNetworkCameras(std::shared_ptr<ImportPlaces> others, const std::string & computer);
}
