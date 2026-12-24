#include "scene_groups.h"

#include <algorithm>

namespace lookfit
{
namespace
{
/// The same view in another frame reaches 0.50, different scenes stay below 0.39.
const float SAME_SCENE = 0.45f;

float similarity(const std::vector<float> & a, const std::vector<float> & b)
{
    using Key = Eigen::Map<const Eigen::VectorXf>;
    return Key(a.data(), Eigen::Index(a.size())).dot(Key(b.data(), Eigen::Index(b.size()))) / float(a.size());
}
}

std::vector<std::vector<size_t>> groupScenes(std::span<const PreparedPhoto> photos)
{
    std::vector<std::vector<size_t>> groups;
    for (size_t i = 0; i < photos.size(); ++i)
    {
        const auto same = std::ranges::find_if(groups, [&](const std::vector<size_t> & group) {
            return std::ranges::any_of(group, [&](size_t other) {
                return similarity(photos[i].samples.scene_key, photos[other].samples.scene_key) > SAME_SCENE;
            });
        });
        if (same == groups.end())
            groups.push_back({i});
        else
            same->push_back(i);
    }
    return groups;
}
}
