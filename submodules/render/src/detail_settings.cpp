#include "detail_settings.h"

#include <algorithm>
#include <cmath>
#include <CVLight/detail.h>

namespace render
{
namespace
{
/// The values between two rows are interpolated by the logarithm of the ISO.
struct Strength
{
    float iso;
    float sharpening;
    std::array<float, 5> grain; /// share of the removed noise that comes back, for details of 1, 2, 4 and 8 pixels and larger ones
    std::array<float, 7> colour_limits; /// colours below this many times the noise are removed, from fine to coarse
};

constexpr std::array STRENGTHS{
    Strength{400.0f, 1.0f, {0.15f, 0.5f, 0.55f, 0.45f, 0.35f}, {2.0f, 2.0f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f}},
    Strength{1600.0f, 0.8f, {0.21f, 0.7f, 0.77f, 0.63f, 0.49f}, {2.0f, 2.0f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f}},
    Strength{6400.0f, 0.6f, {0.2f, 0.55f, 0.55f, 0.45f, 0.35f}, {3.0f, 2.5f, 1.8f, 2.0f, 2.2f, 2.5f, 3.0f}},
};

constexpr float SLIDER_MIDDLE = 50.0f;

Strength strengthAt(float iso)
{
    const auto above = std::ranges::find_if(STRENGTHS, [&](const Strength & row) { return row.iso >= iso; });
    if (above == STRENGTHS.begin())
        return STRENGTHS.front();
    if (above == STRENGTHS.end())
        return STRENGTHS.back();
    const Strength & below = *std::prev(above);
    const float share = std::log(iso / below.iso) / std::log(above->iso / below.iso);
    Strength result{iso, std::lerp(below.sharpening, above->sharpening, share), {}, {}};
    for (size_t i = 0; i < result.grain.size(); ++i)
        result.grain[i] = std::lerp(below.grain[i], above->grain[i], share);
    for (size_t i = 0; i < result.colour_limits.size(); ++i)
        result.colour_limits[i] = std::lerp(below.colour_limits[i], above->colour_limits[i], share);
    return result;
}
}

DetailSettings detailSettings(const model::EditState & state)
{
    const model::Detail & detail = state.detail;
    DetailSettings settings{.sharpening = detail.sharpening / SLIDER_MIDDLE, .highlights = detail.highlights};
    if (detail.noise_reduction == model::NoiseReduction::Automatic)
        settings.brightness = settings.colour = 1.0f;
    else if (detail.noise_reduction == model::NoiseReduction::Custom)
    {
        settings.brightness = detail.brightness_noise / SLIDER_MIDDLE;
        settings.colour = detail.colour_noise / SLIDER_MIDDLE;
    }
    settings.fringes = state.lens.fringes && !settings.isOff();
    return settings;
}

cvl::DetailValues detailValues(const DetailSettings & settings, float iso)
{
    const Strength strength = strengthAt(iso);
    const auto variance = [](float value) { return std::max(value, 1.0f) * std::max(value, 1.0f); };
    cvl::DetailValues values;
    values.brightness = std::min(settings.brightness, 1.0f);
    values.brightness_strength = variance(settings.brightness);
    values.colour = std::min(settings.colour, 1.0f);
    values.colour_strength = variance(settings.colour);
    values.sharpening = settings.sharpening * strength.sharpening;
    values.grain = strength.grain;
    values.colour_limits = strength.colour_limits;
    return values;
}
}
