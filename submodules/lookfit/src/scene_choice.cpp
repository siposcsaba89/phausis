#include "scene_choice.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include "scene_key.h"

namespace lookfit
{
namespace
{
/// Differences that count as much as two pictures with nothing in common.
const float LIGHT_STEP = 4.0f; /// exposure values
const float COLOUR_STEP = 80.0f; /// mired

const float OUTDOOR_LIGHT = 12.0f;
const float MIN_TEMPERATURE_RANGE = 500.0f;
const float MIN_SHARE = 0.02f;

float distance(const SceneFacts & a, const SceneFacts & b, float similarity)
{
    const float light = a.light_level && b.light_level ? std::abs(*a.light_level - *b.light_level) / LIGHT_STEP : 0.0f;
    const float colour = std::abs(1e6f / a.temperature - 1e6f / b.temperature) / COLOUR_STEP;
    return std::min(light, 1.0f) + std::min(colour, 1.0f) + 1.0f - similarity;
}
}

std::vector<const SceneFacts *> chooseScenes(std::span<const SceneFacts * const> photos, size_t most)
{
    std::vector<const SceneFacts *> chosen;
    std::vector<float> nearest(photos.size(), std::numeric_limits<float>::max());
    const float used = -1.0f;
    for (const bool is_poor : {false, true})
        while (chosen.size() < most)
        {
            size_t best = photos.size();
            for (size_t i = 0; i < photos.size(); ++i)
                if (photos[i]->is_poor == is_poor && nearest[i] != used && (best == photos.size() || nearest[i] > nearest[best]))
                    best = i;
            if (best == photos.size())
                break;
            chosen.push_back(photos[best]);
            for (size_t i = 0; i < photos.size(); ++i)
            {
                if (nearest[i] == used)
                    continue;
                const float alike = similarity(photos[best]->key, photos[i]->key);
                nearest[i] = i == best || alike > SAME_SCENE ? used :
                    std::min(nearest[i], distance(*photos[best], *photos[i], alike));
            }
        }
    return chosen;
}

std::vector<model::LookGap> findGaps(std::span<const SceneFacts * const> scenes)
{
    using model::LookGap;
    std::vector<LookGap> gaps;
    if (scenes.empty())
        return gaps;

    const auto knows_light = [](const SceneFacts * scene) { return scene->light_level.has_value(); };
    const auto is_outdoor = [](const SceneFacts * scene) { return scene->light_level.value_or(0.0f) >= OUTDOOR_LIGHT; };
    if (std::ranges::any_of(scenes, knows_light) && std::ranges::none_of(scenes, is_outdoor))
        gaps.push_back(LookGap::BrightOutdoor);
    const auto [coldest, warmest] = std::ranges::minmax(scenes, {}, &SceneFacts::temperature);
    if (warmest->temperature - coldest->temperature < MIN_TEMPERATURE_RANGE)
        gaps.push_back(LookGap::OtherLight);

    const std::pair<ColourKind, LookGap> kinds[] = {
        {ColourKind::BlueSky, LookGap::BlueSky}, {ColourKind::GreenPlants, LookGap::GreenPlants},
        {ColourKind::RedOrOrange, LookGap::RedOrOrange}, {ColourKind::Skin, LookGap::Skin},
        {ColourKind::Bright, LookGap::BrightAreas}, {ColourKind::Dark, LookGap::DarkAreas}};
    for (const auto & [kind, gap] : kinds)
    {
        float share = 0.0f;
        for (const SceneFacts * scene : scenes)
            share += scene->shares[size_t(kind)] / float(scenes.size());
        if (share < MIN_SHARE)
            gaps.push_back(gap);
    }
    return gaps;
}
}
