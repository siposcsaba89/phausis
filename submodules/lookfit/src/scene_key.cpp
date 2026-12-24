#include "scene_key.h"

#include <cmath>
#include <Eigen/Dense>

namespace lookfit
{
namespace
{
const model::Size KEY_SIZE{64, 48};
}

std::vector<float> sceneKey(const Plane & luminance)
{
    std::vector<float> key = reduce(luminance, KEY_SIZE).values;
    Eigen::Map<Eigen::ArrayXf> values(key.data(), Eigen::Index(key.size()));
    values -= values.mean();
    values /= std::sqrt(values.square().mean()) + 1e-6f;
    return key;
}

float similarity(const std::vector<float> & key_a, const std::vector<float> & key_b)
{
    using Key = Eigen::Map<const Eigen::VectorXf>;
    return Key(key_a.data(), Eigen::Index(key_a.size())).dot(Key(key_b.data(), Eigen::Index(key_b.size()))) / float(key_a.size());
}
}
