#pragma once

#include <vector>
#include "plane.h"

namespace lookfit
{
/// The same view in another frame reaches 0.50, different scenes stay below 0.39.
inline constexpr float SAME_SCENE = 0.45f;

/// Small picture without brightness and contrast, for finding photos of the same scene. Display values.
std::vector<float> sceneKey(const Plane & luminance);
/// 1 for equal pictures, about 0 for different ones.
float similarity(const std::vector<float> & key_a, const std::vector<float> & key_b);
}
