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

const float MIN_CURVE_STEP = 1e-6f;

std::unexpected<model::Error> invalid(const std::string & message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, message});
}

model::Result<ParamValue> checkNumber(const ParamInfo & info, const ParamValue & value)
{
    float number;
    if (const float * f = std::get_if<float>(&value))
        number = *f;
    else if (const int * i = std::get_if<int>(&value))
        number = static_cast<float>(*i);
    else
        return invalid(std::format("{} must be a number", info.name));
    const NumberRange & range = std::get<NumberRange>(info.limits);
    if (!std::isfinite(number) || number < range.min || number > range.max)
        return invalid(std::format("{} must be from {} to {}", info.name, range.min, range.max));
    return number;
}

model::Result<ParamValue> checkName(const ParamInfo & info, const ParamValue & value)
{
    const auto & names = std::get<std::vector<std::string_view>>(info.limits);
    const std::string * name = std::get_if<std::string>(&value);
    if (name && std::ranges::contains(names, *name))
        return *name;
    std::string allowed;
    for (std::string_view n : names)
        allowed += (allowed.empty() ? "" : ", ") + std::string(n);
    return invalid(std::format("{} must be one of: {}", info.name, allowed));
}

model::Result<ParamValue> checkProfile(const ParamInfo & info, const ParamValue & value, const PhotoProfiles & profiles)
{
    const std::string * text = std::get_if<std::string>(&value);
    if (!text)
        return invalid(std::format("{} must be a text", info.name));
    const auto id = color::parseProfileId(*text);
    if (!id)
        return invalid(id.error());
    if (const auto profile = profiles.find(*id); !profile)
        return std::unexpected(profile.error());
    return color::toString(*id);
}

model::Result<ParamValue> checkCurveValue(const ParamInfo & info, const ParamValue & value)
{
    const color::ToneCurve * curve = std::get_if<color::ToneCurve>(&value);
    if (!curve)
        return invalid(std::format("{} must be a curve", info.name));
    return checkCurve(*curve);
}

model::Result<ParamValue> checkCropValue(const ParamInfo & info, const ParamValue & value)
{
    const color::Crop * crop = std::get_if<color::Crop>(&value);
    if (!crop)
        return invalid(std::format("{} must be a rectangle", info.name));
    return checkCrop(*crop);
}

model::Result<ParamValue> checkSwitch(const ParamInfo & info, const ParamValue & value)
{
    if (!std::holds_alternative<bool>(value))
        return invalid(std::format("{} must be true or false", info.name));
    return value;
}

model::Result<ParamValue> checkSpotsValue(const ParamInfo & info, const ParamValue & value)
{
    const model::Spots * spots = std::get_if<model::Spots>(&value);
    if (!spots)
        return invalid(std::format("{} must be a list of spots", info.name));
    if (const auto checked = checkSpots(*spots); !checked)
        return std::unexpected(checked.error());
    return value;
}

model::Result<ParamValue> checkLocalAdjustmentsValue(const ParamInfo & info, const ParamValue & value)
{
    const model::LocalAdjustments * adjustments = std::get_if<model::LocalAdjustments>(&value);
    if (!adjustments)
        return invalid(std::format("{} must be a list of gradients", info.name));
    if (const auto checked = checkLocalAdjustments(*adjustments); !checked)
        return std::unexpected(checked.error());
    return value;
}

bool isBetween(float value, float min, float max)
{
    return value >= min && value <= max;
}

model::Result<void> checkPosition(model::Point point)
{
    using model::LocalAdjustment;
    if (!isBetween(point.x, LocalAdjustment::MIN_POSITION, LocalAdjustment::MAX_POSITION) ||
        !isBetween(point.y, LocalAdjustment::MIN_POSITION, LocalAdjustment::MAX_POSITION))
        return invalid(std::format("the positions of a gradient must be from {} to {} of the photo", LocalAdjustment::MIN_POSITION,
            LocalAdjustment::MAX_POSITION));
    return {};
}

model::Result<void> checkShape(const model::LinearShape & shape)
{
    for (const model::Point point : {shape.start, shape.end})
        if (const auto checked = checkPosition(point); !checked)
            return checked;
    if (std::hypot(shape.end.x - shape.start.x, shape.end.y - shape.start.y) < model::LocalAdjustment::MIN_LENGTH)
        return invalid("the start and the end of a gradient are too close together");
    return {};
}

model::Result<void> checkShape(const model::RadialShape & shape)
{
    using model::LocalAdjustment;
    if (const auto checked = checkPosition(shape.centre); !checked)
        return checked;
    for (const float radius : {shape.radius_x, shape.radius_y})
        if (!isBetween(radius, LocalAdjustment::MIN_RADIUS, LocalAdjustment::MAX_RADIUS))
            return invalid(std::format("the radii of a gradient must be from {} to {} of the width of the photo",
                LocalAdjustment::MIN_RADIUS, LocalAdjustment::MAX_RADIUS));
    if (!isBetween(shape.angle, -180.0f, 180.0f))
        return invalid("the angle of a gradient must be from -180 to 180");
    if (!isBetween(shape.feather, 0.0f, 1.0f))
        return invalid("the feather of a gradient must be from 0 to 1");
    return {};
}

bool isAsShot(const model::EditPatch & patch)
{
    const auto mode = patch.values.find(ParamId::white_balance_mode);
    return mode != patch.values.end() && std::get<std::string>(mode->second) == AS_SHOT;
}

/// What both kinds of noise have with this patch, if it is not custom.
std::optional<float> fixedNoise(const model::EditPatch & patch)
{
    const auto it = patch.values.find(ParamId::noise_reduction);
    if (it == patch.values.end())
        return std::nullopt;
    switch (toNoiseReduction(std::get<std::string>(it->second)))
    {
    case model::NoiseReduction::Automatic: return model::Detail().brightness_noise;
    case model::NoiseReduction::Off: return 0.0f;
    case model::NoiseReduction::Custom: return std::nullopt;
    }
    std::unreachable();
}

bool isNoise(ParamId id)
{
    return id == ParamId::brightness_noise || id == ParamId::colour_noise;
}

float numberOr(const model::EditPatch & patch, ParamId id, float other)
{
    const auto it = patch.values.find(id);
    return it == patch.values.end() ? other : std::get<float>(it->second);
}
}

model::Result<ParamValue> checkValue(ParamId id, const ParamValue & value, const PhotoProfiles & profiles)
{
    const ParamInfo * info = findParam(id);
    if (!info)
        return invalid("unknown parameter");
    switch (info->type)
    {
    case ParamType::Number: return checkNumber(*info, value);
    case ParamType::Name: return checkName(*info, value);
    case ParamType::Profile: return checkProfile(*info, value, profiles);
    case ParamType::Curve: return checkCurveValue(*info, value);
    case ParamType::Crop: return checkCropValue(*info, value);
    case ParamType::Switch: return checkSwitch(*info, value);
    case ParamType::Spots: return checkSpotsValue(*info, value);
    case ParamType::LocalAdjustments: return checkLocalAdjustmentsValue(*info, value);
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

model::Result<color::Crop> checkCrop(const color::Crop & crop)
{
    if (!color::isUsable(crop))
        return invalid(std::format("the crop must have its centre on the photo, and its width and height must be from {} to 1 "
            "of the photo", color::Crop::MIN_SIDE));
    return crop;
}

model::Result<void> checkSpots(const model::Spots & spots)
{
    if (spots.size() > model::Spot::MAX_COUNT)
        return invalid(std::format("a photo can have at most {} spots", model::Spot::MAX_COUNT));
    const auto isShare = [](float value) { return value >= 0.0f && value <= 1.0f; };
    for (const model::Spot & spot : spots)
    {
        if (!isShare(spot.centre.x) || !isShare(spot.centre.y) || !isShare(spot.source.x) || !isShare(spot.source.y))
            return invalid("the positions of a spot must be from 0 to 1 of the photo");
        if (!(spot.radius >= model::Spot::MIN_RADIUS && spot.radius <= model::Spot::MAX_RADIUS))
            return invalid(std::format("the radius of a spot must be from {} to {} of the width of the photo", model::Spot::MIN_RADIUS,
                model::Spot::MAX_RADIUS));
    }
    return {};
}

model::Result<void> checkLocalAdjustments(const model::LocalAdjustments & adjustments)
{
    if (adjustments.size() > model::LocalAdjustment::MAX_COUNT)
        return invalid(std::format("a photo can have at most {} gradients", model::LocalAdjustment::MAX_COUNT));
    for (const model::LocalAdjustment & adjustment : adjustments)
    {
        if (const auto checked = std::visit([](const auto & shape) { return checkShape(shape); }, adjustment.shape); !checked)
            return checked;
        for (const LocalSetting & setting : localSettings())
            if (!isBetween(adjustment.settings.*setting.field, setting.range.min, setting.range.max))
                return invalid(std::format("{} of a gradient must be from {} to {}", findParam(setting.param)->name, setting.range.min,
                    setting.range.max));
    }
    return {};
}

model::Result<model::EditPatch> checkPatch(const model::EditPatch & patch, const PhotoProfiles & profiles,
    const model::EditState * current)
{
    model::EditPatch result;
    for (const auto & [id, value] : patch.values)
    {
        if (current && findParam(id) && value == currentValue(*current, id, profiles))
        {
            result.values.emplace(id, value);
            continue;
        }
        auto checked = checkValue(id, value, profiles);
        if (!checked)
            return std::unexpected(checked.error());
        result.values.emplace(id, std::move(*checked));
    }
    if (isAsShot(result) && (result.values.contains(ParamId::temperature) || result.values.contains(ParamId::tint)))
        return invalid("white_balance_mode as_shot cannot be combined with temperature or tint");
    if (const auto noise = fixedNoise(result))
        for (const ParamId id : {ParamId::brightness_noise, ParamId::colour_noise})
            if (numberOr(result, id, *noise) != *noise)
                return invalid("brightness_noise and colour_noise need the noise_reduction custom");
    return result;
}

void setValue(model::EditPatch & patch, ParamId id, ParamValue value)
{
    if ((id == ParamId::temperature || id == ParamId::tint) && isAsShot(patch))
        patch.values.erase(ParamId::white_balance_mode);
    if (isNoise(id) && fixedNoise(patch))
        patch.values.erase(ParamId::noise_reduction);
    patch.values.insert_or_assign(id, std::move(value));
    if (id == ParamId::noise_reduction && fixedNoise(patch))
    {
        patch.values.erase(ParamId::brightness_noise);
        patch.values.erase(ParamId::colour_noise);
    }
    if (id == ParamId::white_balance_mode && isAsShot(patch))
    {
        patch.values.erase(ParamId::temperature);
        patch.values.erase(ParamId::tint);
    }
}

model::EditState applyPatch(model::EditState state, const model::EditPatch & patch, const PhotoProfiles & profiles)
{
    bool custom = false;
    const model::Detail before = state.detail;
    for (const auto & [id, value] : patch.values)
    {
        if (const auto & field = findParam(id)->field)
        {
            field->write(state, value);
            continue;
        }
        switch (id)
        {
        case ParamId::profile: state.profile = color::parseProfileId(std::get<std::string>(value)).value(); break;
        case ParamId::white_balance_mode: custom = !isAsShot(patch); break;
        case ParamId::temperature:
        case ParamId::tint: custom = true; break;
        case ParamId::tone_curve: state.tone.curve = std::get<color::ToneCurve>(value); break;
        case ParamId::noise_reduction:
            state.detail.noise_reduction = toNoiseReduction(std::get<std::string>(value));
            if (state.detail.noise_reduction == model::NoiseReduction::Custom && before.noise_reduction == model::NoiseReduction::Off)
                state.detail.brightness_noise = state.detail.colour_noise = model::Detail().brightness_noise;
            break;
        case ParamId::brightness_noise:
            state.detail.brightness_noise = std::get<float>(value);
            state.detail.noise_reduction = model::NoiseReduction::Custom;
            break;
        case ParamId::colour_noise:
            state.detail.colour_noise = std::get<float>(value);
            state.detail.noise_reduction = model::NoiseReduction::Custom;
            break;
        case ParamId::crop: state.framing.crop = std::get<color::Crop>(value); break;
        case ParamId::spots: state.spots = std::get<model::Spots>(value); break;
        case ParamId::local_adjustments: state.local_adjustments = std::get<model::LocalAdjustments>(value); break;
        case ParamId::turn: state.framing.turn = std::stoi(std::get<std::string>(value)); break;
        default: break;
        }
    }
    if (const auto noise = fixedNoise(patch))
    {
        state.detail.noise_reduction = toNoiseReduction(std::get<std::string>(patch.values.at(ParamId::noise_reduction)));
        state.detail.brightness_noise = state.detail.colour_noise = *noise;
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

ParamValue currentValue(const model::EditState & state, ParamId id, const PhotoProfiles & profiles)
{
    if (auto value = storedValue(state, id))
        return std::move(*value);
    const color::ColorTemperature calculated = profiles.whiteBalance(state);
    return id == ParamId::temperature ? calculated.temperature() : calculated.tint();
}

model::EditPatch resetPatch(const std::set<ParamId> & settings, const model::EditState & state,
    const PhotoProfiles & profiles)
{
    model::EditState unedited;
    unedited.profile = settings.contains(ParamId::profile) ? profiles.defaultId() : state.profile;
    model::EditPatch patch;
    for (const ParamId id : settings)
        if (auto value = storedValue(unedited, id); value && !isNoise(id))
            setValue(patch, id, std::move(*value));

    const bool brightness = settings.contains(ParamId::brightness_noise), colour = settings.contains(ParamId::colour_noise);
    if ((brightness || colour) && !settings.contains(ParamId::noise_reduction))
    {
        const float usual = unedited.detail.brightness_noise;
        if ((brightness || state.detail.brightness_noise == usual) && (colour || state.detail.colour_noise == usual))
            setValue(patch, ParamId::noise_reduction, std::string(AUTOMATIC));
        else
            setValue(patch, brightness ? ParamId::brightness_noise : ParamId::colour_noise, usual);
    }

    const bool temperature = settings.contains(ParamId::temperature), tint = settings.contains(ParamId::tint);
    if (!state.white_balance.custom || settings.contains(ParamId::white_balance_mode) || (!temperature && !tint))
        return patch;
    const color::ColorTemperature as_shot = profiles.whiteBalance(unedited);
    model::WhiteBalance::Custom result = *state.white_balance.custom;
    if (temperature)
        result.temperature = as_shot.temperature();
    if (tint)
        result.tint = as_shot.tint();
    if (result == model::WhiteBalance::Custom(as_shot.temperature(), as_shot.tint()))
        setValue(patch, ParamId::white_balance_mode, std::string(AS_SHOT));
    else
    {
        setValue(patch, ParamId::temperature, result.temperature);
        setValue(patch, ParamId::tint, result.tint);
    }
    return patch;
}
}
