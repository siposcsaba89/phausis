#pragma once

#include <span>
#include <vector>
#include "scene_facts.h"

namespace lookfit
{
/// Photos of different scenes that differ in light, colour of the light and content. Poor ones only when there are too few others.
std::vector<const SceneFacts *> chooseScenes(std::span<const SceneFacts * const> photos, size_t most);

/// What these photos do not show enough of.
std::vector<model::LookGap> findGaps(std::span<const SceneFacts * const> scenes);
}
