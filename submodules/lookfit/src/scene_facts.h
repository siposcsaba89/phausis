#pragma once

#include <array>
#include <expected>
#include <optional>
#include <string>
#include <vector>
#include <model/look_fit.h>
#include <model/photo.h>

namespace lookfit
{
/// Kinds of colours that a look should have seen.
enum class ColourKind
{
    BlueSky,
    GreenPlants,
    RedOrOrange,
    Skin,
    Bright,
    Dark,
    Count
};
using ColourShares = std::array<float, size_t(ColourKind::Count)>; /// of the pixels

/// What the metadata and the thumbnail of a photo tell.
struct SceneFacts
{
    model::PhotoId photo;
    std::string camera;
    std::optional<std::string> picture_style;
    bool has_plain_tones = false; /// it is known that no tone option was active
    bool is_poor = false; /// noisy, or too dark or too bright in most places
    std::optional<float> light_level; /// exposure value at ISO 100
    float temperature = 0.0f; /// of the light, in kelvin
    std::vector<float> key; /// for finding the same scene
    ColourShares shares{};
};

std::expected<SceneFacts, model::SkipReason> readScene(model::PhotoSource & source, const model::PhotoId & photo);
}
