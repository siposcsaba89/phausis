#include "scene_facts.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "photo_checks.h"
#include "plane.h"
#include "scene_key.h"

namespace lookfit
{
namespace
{
const int32_t MOST_USUAL_ISO = 6400;
const float MIN_WELL_EXPOSED = 0.05f;
const float USUALLY_WELL_EXPOSED = 0.4f;
const int MOST_GREY = 3; /// difference between the channels in a picture without colours
const float MIN_COLOURED = 0.005f;

std::optional<float> lightLevel(const model::Metadata & metadata)
{
    if (!metadata.aperture || !metadata.shutter_seconds || !metadata.iso)
        return std::nullopt;
    return float(std::log2(*metadata.aperture * *metadata.aperture / *metadata.shutter_seconds * 100.0 / *metadata.iso));
}

struct Area
{
    int x, y, width, height;
};

/// Without the black bars that some cameras add to the thumbnail.
Area pictureArea(model::Size size, const color::Rect2i & photo)
{
    const int width = std::min(size.width, int(std::lround(double(size.height) * photo.w / photo.h)));
    const int height = std::min(size.height, int(std::lround(double(size.width) * photo.h / photo.w)));
    return {(size.width - width) / 2, (size.height - height) / 2, width, height};
}

struct Colour
{
    float hue; /// in degrees, -60 to 300
    float saturation;
    float value;
};

Colour toHsv(float r, float g, float b)
{
    const float high = std::max({r, g, b}), range = high - std::min({r, g, b});
    if (range <= 0.0f)
        return {0.0f, 0.0f, high};
    const float hue = high == r ? (g - b) / range : high == g ? 2.0f + (b - r) / range : 4.0f + (r - g) / range;
    return {60.0f * hue, range / high, high};
}

bool isKind(ColourKind kind, const Colour & colour, float luminance)
{
    const auto isHue = [&](float from, float to) { return colour.hue >= from && colour.hue <= to; };
    switch (kind)
    {
    case ColourKind::BlueSky: return isHue(190, 250) && colour.saturation > 0.2f && colour.value > 0.4f;
    case ColourKind::GreenPlants: return isHue(60, 160) && colour.saturation > 0.2f && colour.value > 0.15f;
    case ColourKind::RedOrOrange: return isHue(-20, 35) && colour.saturation > 0.6f && colour.value > 0.3f;
    case ColourKind::Skin: return isHue(5, 40) && colour.saturation > 0.2f && colour.saturation <= 0.6f && colour.value > 0.4f;
    case ColourKind::Bright: return luminance > 0.8f;
    case ColourKind::Dark: return luminance < 0.1f;
    default: return false;
    }
}

struct Picture
{
    Plane luminance;
    ColourShares shares{};
    float well_exposed = 0.0f;
    float coloured = 0.0f;
};

Picture readThumbnail(const model::Image & image, const Area & area)
{
    const int channels = image.format == model::OutputFormat::Rgba8 ? 4 : 3;
    const uint8_t * pixels = reinterpret_cast<const uint8_t *>(image.pixels.data());
    const float one = 1.0f / float(area.width * area.height);
    Picture picture{Plane({area.width, area.height})};
    for (int y = 0; y < area.height; ++y)
        for (int x = 0; x < area.width; ++x)
        {
            const uint8_t * p = pixels + (size_t(area.y + y) * image.size.width + area.x + x) * channels;
            const auto [low, high] = std::minmax({p[0], p[1], p[2]});
            const float luminance = (p[0] + 2 * p[1] + p[2]) / (4.0f * 255.0f);
            const Colour colour = toHsv(p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f);
            picture.luminance.row(y)[x] = luminance;
            picture.well_exposed += low > 6 && high < 249 ? one : 0.0f;
            picture.coloured += high - low > MOST_GREY ? one : 0.0f;
            for (size_t kind = 0; kind < picture.shares.size(); ++kind)
                picture.shares[kind] += isKind(ColourKind(kind), colour, luminance) ? one : 0.0f;
        }
    return picture;
}
}

std::expected<SceneFacts, model::SkipReason> readScene(model::PhotoSource & source, const model::PhotoId & photo)
{
    const auto info = source.readInfo(photo);
    if (!info)
        return std::unexpected(model::SkipReason::Unreadable);
    if (const auto reason = checkPhoto(*info))
        return std::unexpected(*reason);
    const auto thumbnail = source.readThumbnail(photo.path, true);
    if (!thumbnail || thumbnail->image.format == model::OutputFormat::Rgb16)
        return std::unexpected(model::SkipReason::SmallPreview);
    const Area area = pictureArea(thumbnail->image.size, info->sensor.linearization.active_area);
    if (area.width < 1 || area.height < 1)
        return std::unexpected(model::SkipReason::SmallPreview);
    const Picture picture = readThumbnail(thumbnail->image, area);
    if (picture.well_exposed < MIN_WELL_EXPOSED)
        return std::unexpected(model::SkipReason::FewSamples);
    if (picture.coloured < MIN_COLOURED)
        return std::unexpected(model::SkipReason::Monochrome);

    const model::Metadata & metadata = info->metadata;
    return SceneFacts{
        .photo = photo,
        .camera = metadata.model,
        .picture_style = metadata.picture_style,
        .has_plain_tones = metadata.tone_adjusted == false,
        .is_poor = metadata.iso.value_or(0) > MOST_USUAL_ISO || picture.well_exposed < USUALLY_WELL_EXPOSED,
        .light_level = lightLevel(metadata),
        .temperature = color::asShotWhiteBalance(info->as_shot_neutral, info->own_profiles.front()).temperature(),
        .key = sceneKey(picture.luminance),
        .shares = picture.shares};
}
}
