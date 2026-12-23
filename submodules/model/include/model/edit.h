#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <color/curve.h>
#include <color/geometry.h>
#include <color/profile.h>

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

struct Tone
{
    float exposure = 0.0f;
    float shadows = 5.0f;
    color::ToneCurve curve;

    bool operator==(const Tone &) const = default;
};

struct EditState
{
    int32_t process_version = 0;
    color::ProfileId profile;
    WhiteBalance white_balance;
    Tone tone;
    color::Framing framing;

    bool operator==(const EditState &) const = default;
};

enum class ParamId
{
    profile,
    white_balance_mode,
    temperature,
    tint,
    exposure,
    shadows,
    tone_curve,
    crop,
    angle,
    turn
};

namespace param
{
using enum ParamId;
}

using ParamValue = std::variant<bool, int, float, std::string, color::ToneCurve, color::Crop>;

struct EditPatch
{
    std::map<ParamId, ParamValue> values;

    bool operator==(const EditPatch &) const = default;
};
}
