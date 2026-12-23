#include "core/param_list.h"

#include <algorithm>
#include <string>
#include <utility>

namespace core
{
namespace
{
using model::ParamId;

/// The compiler rejects this file when a ParamId is missing here.
std::optional<ParamInfo> describe(ParamId id)
{
    switch (id)
    {
    case ParamId::profile:
        return ParamInfo{id, "profile", "Profile", "", ParamType::Profile, {}, DefaultRule::PhotoProfile};
    case ParamId::white_balance_mode:
        return ParamInfo{id, "white_balance_mode", "White balance", "", ParamType::Name,
            std::vector{AS_SHOT, CUSTOM}, DefaultRule::Fixed};
    case ParamId::temperature:
        return ParamInfo{id, "temperature", "Temperature", "K", ParamType::Number,
            NumberRange{1700.0f, 50000.0f, 0, Scale::Logarithmic}, DefaultRule::AsShot};
    case ParamId::tint:
        return ParamInfo{id, "tint", "Tint", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::AsShot};
    case ParamId::exposure:
        return ParamInfo{id, "exposure", "Exposure", "EV", ParamType::Number, NumberRange{-10.0f, 10.0f, 2},
            DefaultRule::Fixed};
    case ParamId::shadows:
        return ParamInfo{id, "shadows", "Shadows", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed};
    case ParamId::tone_curve:
        return ParamInfo{id, "tone_curve", "Tone curve", "", ParamType::Curve, {}, DefaultRule::Fixed};
    }
    return std::nullopt;
}

std::vector<ParamInfo> describeAll()
{
    std::vector<ParamInfo> result;
    while (auto info = describe(ParamId(result.size())))
        result.push_back(std::move(*info));
    return result;
}
}

const std::vector<ParamInfo> & paramList()
{
    static const std::vector<ParamInfo> list = describeAll();
    return list;
}

const ParamInfo * findParam(ParamId id)
{
    const auto it = std::ranges::find(paramList(), id, &ParamInfo::id);
    return it == paramList().end() ? nullptr : &*it;
}

const ParamInfo * findParam(std::string_view name)
{
    const auto it = std::ranges::find(paramList(), name, &ParamInfo::name);
    return it == paramList().end() ? nullptr : &*it;
}

std::optional<model::ParamValue> storedValue(const model::EditState & state, ParamId id)
{
    const auto & custom = state.white_balance.custom;
    switch (id)
    {
    case ParamId::profile: return color::toString(state.profile);
    case ParamId::white_balance_mode: return std::string(custom ? CUSTOM : AS_SHOT);
    case ParamId::temperature: return custom ? std::optional<model::ParamValue>(custom->temperature) : std::nullopt;
    case ParamId::tint: return custom ? std::optional<model::ParamValue>(custom->tint) : std::nullopt;
    case ParamId::exposure: return state.tone.exposure;
    case ParamId::shadows: return state.tone.shadows;
    case ParamId::tone_curve: return state.tone.curve;
    }
    return std::nullopt;
}
}
