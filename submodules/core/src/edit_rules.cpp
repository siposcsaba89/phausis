#include "core/edit_rules.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace core
{
namespace
{
using model::ParamId;
using model::ParamValue;

enum class ParamType
{
    Number,
    Name,
    Profile,
    Curve
};

struct ParamRule
{
    ParamId id;
    std::string_view name;
    ParamType type;
    float min = 0.0f;
    float max = 0.0f;
    std::vector<std::string_view> names;
};

const std::vector<ParamRule> RULES = {
    {ParamId::profile, "profile", ParamType::Profile},
    {ParamId::white_balance_mode, "white_balance_mode", ParamType::Name, 0.0f, 0.0f, {AS_SHOT, CUSTOM}},
    {ParamId::temperature, "temperature", ParamType::Number, 1700.0f, 50000.0f},
    {ParamId::tint, "tint", ParamType::Number, -100.0f, 100.0f},
    {ParamId::exposure, "exposure", ParamType::Number, -10.0f, 10.0f},
    {ParamId::shadows, "shadows", ParamType::Number, -100.0f, 100.0f},
    {ParamId::tone_curve, "tone_curve", ParamType::Curve},
};

const float MIN_CURVE_STEP = 1e-6f;

std::unexpected<model::Error> invalid(const std::string & message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, message});
}

model::Result<ParamValue> checkNumber(const ParamRule & rule, const ParamValue & value)
{
    float number;
    if (const float * f = std::get_if<float>(&value))
        number = *f;
    else if (const int * i = std::get_if<int>(&value))
        number = static_cast<float>(*i);
    else
        return invalid(std::format("{} must be a number", rule.name));
    if (!std::isfinite(number) || number < rule.min || number > rule.max)
        return invalid(std::format("{} must be from {} to {}", rule.name, rule.min, rule.max));
    return number;
}

model::Result<ParamValue> checkName(const ParamRule & rule, const ParamValue & value)
{
    const std::string * name = std::get_if<std::string>(&value);
    if (name && std::ranges::contains(rule.names, *name))
        return *name;
    std::string allowed;
    for (std::string_view n : rule.names)
        allowed += (allowed.empty() ? "" : ", ") + std::string(n);
    return invalid(std::format("{} must be one of: {}", rule.name, allowed));
}

model::Result<ParamValue> checkProfile(const ParamRule & rule, const ParamValue & value, const PhotoProfiles & profiles)
{
    const std::string * text = std::get_if<std::string>(&value);
    if (!text)
        return invalid(std::format("{} must be a text", rule.name));
    const auto id = color::parseProfileId(*text);
    if (!id)
        return invalid(id.error());
    if (const auto profile = profiles.find(*id); !profile)
        return std::unexpected(profile.error());
    return color::toString(*id);
}

model::Result<ParamValue> checkCurveValue(const ParamRule & rule, const ParamValue & value)
{
    const color::ToneCurve * curve = std::get_if<color::ToneCurve>(&value);
    if (!curve)
        return invalid(std::format("{} must be a curve", rule.name));
    return checkCurve(*curve);
}

bool isAsShot(const model::EditPatch & patch)
{
    const auto mode = patch.values.find(ParamId::white_balance_mode);
    return mode != patch.values.end() && std::get<std::string>(mode->second) == AS_SHOT;
}

float numberOr(const model::EditPatch & patch, ParamId id, float other)
{
    const auto it = patch.values.find(id);
    return it == patch.values.end() ? other : std::get<float>(it->second);
}
}

model::Result<ParamValue> checkValue(ParamId id, const ParamValue & value, const PhotoProfiles & profiles)
{
    const auto rule = std::ranges::find(RULES, id, &ParamRule::id);
    if (rule == RULES.end())
        return invalid("unknown parameter");
    switch (rule->type)
    {
    case ParamType::Number: return checkNumber(*rule, value);
    case ParamType::Name: return checkName(*rule, value);
    case ParamType::Profile: return checkProfile(*rule, value, profiles);
    case ParamType::Curve: return checkCurveValue(*rule, value);
    }
    std::unreachable();
}

model::Result<color::ToneCurve> checkCurve(color::ToneCurve curve)
{
    for (const Eigen::Vector2f & point : curve.points)
        if (!point.allFinite() || point.minCoeff() < 0.0f || point.maxCoeff() > 1.0f)
            return invalid("the points of a curve must be from 0 to 1");
    if (curve.points.size() == 1)
        return invalid("a curve needs at least two points, or none");
    std::ranges::sort(curve.points, {}, [](const Eigen::Vector2f & point) { return point.x(); });
    for (size_t i = 1; i < curve.points.size(); ++i)
        if (curve.points[i].x() - curve.points[i - 1].x() < MIN_CURVE_STEP)
            return invalid("two points of a curve have the same x");
    return curve;
}

model::Result<model::EditPatch> checkPatch(const model::EditPatch & patch, const PhotoProfiles & profiles)
{
    model::EditPatch result;
    for (const auto & [id, value] : patch.values)
    {
        auto checked = checkValue(id, value, profiles);
        if (!checked)
            return std::unexpected(checked.error());
        result.values.emplace(id, std::move(*checked));
    }
    if (isAsShot(result) && (result.values.contains(ParamId::temperature) || result.values.contains(ParamId::tint)))
        return invalid("white balance cannot be as shot and have a temperature or tint");
    return result;
}

void setValue(model::EditPatch & patch, ParamId id, ParamValue value)
{
    if ((id == ParamId::temperature || id == ParamId::tint) && isAsShot(patch))
        patch.values.erase(ParamId::white_balance_mode);
    patch.values.insert_or_assign(id, std::move(value));
    if (id == ParamId::white_balance_mode && isAsShot(patch))
    {
        patch.values.erase(ParamId::temperature);
        patch.values.erase(ParamId::tint);
    }
}

model::EditState applyPatch(model::EditState state, const model::EditPatch & patch, const PhotoProfiles & profiles)
{
    bool custom = false;
    for (const auto & [id, value] : patch.values)
    {
        switch (id)
        {
        case ParamId::profile: state.profile = color::parseProfileId(std::get<std::string>(value)).value(); break;
        case ParamId::white_balance_mode: custom = !isAsShot(patch); break;
        case ParamId::temperature:
        case ParamId::tint: custom = true; break;
        case ParamId::exposure: state.tone.exposure = std::get<float>(value); break;
        case ParamId::shadows: state.tone.shadows = std::get<float>(value); break;
        case ParamId::tone_curve: state.tone.curve = std::get<color::ToneCurve>(value); break;
        }
    }
    if (isAsShot(patch))
        state.white_balance.custom.reset();
    if (custom)
    {
        const color::ColorTemperature current = profiles.whiteBalance(state);
        state.white_balance.custom.emplace(numberOr(patch, ParamId::temperature, current.temperature()),
                                           numberOr(patch, ParamId::tint, current.tint()));
    }
    return state;
}
}
