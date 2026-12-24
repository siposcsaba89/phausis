#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include "samples.h"

namespace lookfit
{
/// Places in the list of photos that show the same scene, in the order of the list.
std::vector<std::vector<size_t>> groupScenes(std::span<const PreparedPhoto> photos);
}
