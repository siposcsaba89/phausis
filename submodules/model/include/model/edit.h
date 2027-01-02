#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include <color/curve.h>
#include <color/geometry.h>
#include <color/profile.h>
#include "model/image.h"

namespace model
{
struct WhiteBalance
{
    struct Custom
    {
        Custom(float temperature, float tint) : temperature(temperature), tint(tint) {}

        float temperature;
        float tint;

        bool operator==(const Custom &) const = default;
    };

    std::optional<Custom> custom; /// empty: as shot

    bool operator==(const WhiteBalance &) const = default;
};

/// All but the exposure from -100 to 100.
struct Tone
{
    float exposure = 0.0f;
    float contrast = 0.0f;
    float highlights = 0.0f;
    float shadows = 0.0f;
    float whites = 0.0f;
    float blacks = 0.0f;
    color::ToneCurve curve;

    bool operator==(const Tone &) const = default;
};

/// From -100 to 100.
struct Colour
{
    float vibrance = 0.0f;
    float saturation = 0.0f;

    bool operator==(const Colour &) const = default;
};

enum class NoiseReduction
{
    Automatic, /// as strong as suits the ISO of the photo
    Custom,
    Off
};

struct Detail
{
    NoiseReduction noise_reduction = NoiseReduction::Automatic;
    float brightness_noise = 50.0f; /// 0 to 100. Always 50 with Automatic, which is the same strength, and 0 with Off
    float colour_noise = 50.0f;
    float sharpening = 50.0f; /// 0 to 100, 50 suits the ISO of the photo
    bool highlights = true; /// clipped ones are rebuilt from the channels that are not clipped

    bool operator==(const Detail &) const = default;
};

/// What is done where the lens can be corrected.
struct LensCorrections
{
    bool fringes = true;
    bool distortion = true;
    bool vignetting = true;

    bool operator==(const LensCorrections &) const = default;
};

/// A round place that is repaired with another one of the same size. Positions are 0 to 1 of the active area of the sensor.
struct Spot
{
    static constexpr size_t MAX_COUNT = 100;
    static constexpr float MIN_RADIUS = 0.0005f;
    static constexpr float MAX_RADIUS = 0.03f;

    Point centre;
    float radius = 0.005f; /// a share of the width of the active area
    Point source; /// its centre
    bool own_source = false; /// the user chose the source, so it moves along with the spot

    bool operator==(const Spot &) const = default;
};

using Spots = std::vector<Spot>;

/// Positions of both shapes are 0 to 1 of the active area of the sensor, in the picture without distortion, like the crop. They can be outside.
/// Full effect at the start and before it, none at the end and after it.
struct LinearShape
{
    Point start;
    Point end;

    bool operator==(const LinearShape &) const = default;
};

struct RadialShape
{
    Point centre;
    float radius_x = 0.25f; /// shares of the width of the active area, so equal numbers are a circle
    float radius_y = 0.25f;
    float angle = 0.0f; /// degrees from the x axis of the picture to that of the ellipse, towards the y axis
    float feather = 0.5f; /// 0 to 1, the share of the radius that is transition
    bool outside = false; /// works outside of the ellipse

    bool operator==(const RadialShape &) const = default;
};

/// In the units of the global settings, to which they are added.
struct LocalSettings
{
    float exposure = 0.0f;
    float contrast = 0.0f;
    float highlights = 0.0f;
    float shadows = 0.0f;
    float saturation = 0.0f;

    bool operator==(const LocalSettings &) const = default;
};

struct LocalAdjustment
{
    static constexpr size_t MAX_COUNT = 16;
    static constexpr float MIN_POSITION = -1.0f;
    static constexpr float MAX_POSITION = 2.0f;
    static constexpr float MIN_LENGTH = 0.001f; /// from the start to the end
    static constexpr float MIN_RADIUS = 0.005f;
    static constexpr float MAX_RADIUS = 2.0f;

    std::variant<LinearShape, RadialShape> shape;
    LocalSettings settings;

    bool operator==(const LocalAdjustment &) const = default;
};

using LocalAdjustments = std::vector<LocalAdjustment>;

struct EditState
{
    int32_t process_version = 0;
    color::ProfileId profile;
    WhiteBalance white_balance;
    Tone tone;
    Colour colour;
    Detail detail;
    LensCorrections lens;
    color::Framing framing;
    Spots spots;
    LocalAdjustments local_adjustments;

    bool operator==(const EditState &) const = default;
};

enum class ParamId
{
    profile,
    white_balance_mode,
    temperature,
    tint,
    vibrance,
    saturation,
    exposure,
    contrast,
    highlights,
    shadows,
    whites,
    blacks,
    tone_curve,
    noise_reduction,
    brightness_noise,
    colour_noise,
    sharpening,
    highlight_repair,
    fringe_correction,
    distortion_correction,
    vignetting_correction,
    crop,
    angle,
    turn,
    spots,
    local_adjustments
};

namespace param
{
using enum ParamId;
}

using ParamValue = std::variant<bool, int, float, std::string, color::ToneCurve, color::Crop, Spots, LocalAdjustments>;

struct EditPatch
{
    std::map<ParamId, ParamValue> values;

    bool operator==(const EditPatch &) const = default;
};
}
