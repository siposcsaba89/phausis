#include "core/param_list.h"

#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

namespace core
{
namespace
{
using model::EditState;
using model::ParamId;

template <auto group, auto member>
constexpr SimpleField FIELD{
    [](const EditState & state) { return model::ParamValue(state.*group.*member); },
    [](EditState & state, const model::ParamValue & value) {
        auto & field = state.*group.*member;
        field = std::get<std::remove_reference_t<decltype(field)>>(value);
    }};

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
    case ParamId::vibrance:
        return ParamInfo{id, "vibrance", "Vibrance", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "like saturation, but weak on skin and on colours that are already strong",
            FIELD<&EditState::colour, &model::Colour::vibrance>};
    case ParamId::saturation:
        return ParamInfo{id, "saturation", "Saturation", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "-100 is black and white", FIELD<&EditState::colour, &model::Colour::saturation>};
    case ParamId::exposure:
        return ParamInfo{id, "exposure", "Exposure", "EV", ParamType::Number, NumberRange{-10.0f, 10.0f, 2},
            DefaultRule::Fixed, "stops of light, +1 doubles it and -1 halves it", FIELD<&EditState::tone, &model::Tone::exposure>};
    case ParamId::contrast:
        return ParamInfo{id, "contrast", "Contrast", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "above 0 makes dark tones darker and bright tones brighter, black and white stay",
            FIELD<&EditState::tone, &model::Tone::contrast>};
    case ParamId::highlights:
        return ParamInfo{id, "highlights", "Highlights", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "below 0 darkens bright areas and keeps their detail, also what a positive exposure made white",
            FIELD<&EditState::tone, &model::Tone::highlights>};
    case ParamId::shadows:
        return ParamInfo{id, "shadows", "Shadows", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "above 0 brightens dark areas and keeps their detail. Black stays black, see blacks",
            FIELD<&EditState::tone, &model::Tone::shadows>};
    case ParamId::whites:
        return ParamInfo{id, "whites", "Whites", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "above 0 makes more of the brightest tones white, also blown areas that exposure made grey, below 0 makes white grey",
            FIELD<&EditState::tone, &model::Tone::whites>};
    case ParamId::blacks:
        return ParamInfo{id, "blacks", "Blacks", "", ParamType::Number, NumberRange{-100.0f, 100.0f, 0},
            DefaultRule::Fixed, "below 0 makes more of the darkest tones black, above 0 makes black grey",
            FIELD<&EditState::tone, &model::Tone::blacks>};
    case ParamId::tone_curve:
        return ParamInfo{id, "tone_curve", "Tone curve", "", ParamType::Curve, {}, DefaultRule::Fixed};
    case ParamId::noise_reduction:
        return ParamInfo{id, "noise_reduction", "Noise reduction", "", ParamType::Name,
            std::vector{AUTOMATIC, CUSTOM, OFF}, DefaultRule::Fixed,
            "automatic suits the camera and the ISO. custom uses brightness_noise and colour_noise"};
    case ParamId::brightness_noise:
        return ParamInfo{id, "brightness_noise", "Brightness noise", "", ParamType::Number, NumberRange{0.0f, 100.0f, 0},
            DefaultRule::Fixed, "how much of it is removed. 50 is as strong as automatic, a change makes noise_reduction custom"};
    case ParamId::colour_noise:
        return ParamInfo{id, "colour_noise", "Colour noise", "", ParamType::Number, NumberRange{0.0f, 100.0f, 0},
            DefaultRule::Fixed, "how much of it is removed. 50 is as strong as automatic, a change makes noise_reduction custom"};
    case ParamId::sharpening:
        return ParamInfo{id, "sharpening", "Sharpening", "", ParamType::Number, NumberRange{0.0f, 100.0f, 0},
            DefaultRule::Fixed, "50 suits the ISO, 0 is off", FIELD<&EditState::detail, &model::Detail::sharpening>};
    case ParamId::highlight_repair:
        return ParamInfo{id, "highlight_repair", "Repair highlights", "", ParamType::Switch, {}, DefaultRule::Fixed,
            "true rebuilds the colour of overexposed areas where not all channels are clipped, without pink or cyan edges, and "
            "lets an exposure below 0 bring them back. It is false for edits that were saved before it existed",
            FIELD<&EditState::detail, &model::Detail::highlights>};
    case ParamId::fringe_correction:
        return ParamInfo{id, "fringe_correction", "Colour fringes", "", ParamType::Switch, {}, DefaultRule::Fixed,
            "true removes the coloured edges that the lens makes towards the borders. lens_corrections of get_photo_info tells "
            "where the data for it comes from", FIELD<&EditState::lens, &model::LensCorrections::fringes>};
    case ParamId::distortion_correction:
        return ParamInfo{id, "distortion_correction", "Distortion", "", ParamType::Switch, {}, DefaultRule::Fixed,
            "true makes lines straight that the lens bends. It changes nothing for a lens without data, see lens_corrections "
            "of get_photo_info", FIELD<&EditState::lens, &model::LensCorrections::distortion>};
    case ParamId::vignetting_correction:
        return ParamInfo{id, "vignetting_correction", "Dark corners", "", ParamType::Switch, {}, DefaultRule::Fixed,
            "true brightens the corners that the lens makes darker (vignetting). It changes nothing for a lens without data, see "
            "lens_corrections of get_photo_info", FIELD<&EditState::lens, &model::LensCorrections::vignetting>};
    case ParamId::crop:
        return ParamInfo{id, "crop", "Crop", "", ParamType::Crop, {}, DefaultRule::Fixed,
            "shares of the photo as the sensor recorded it, before it is turned upright. A crop that reaches over the edge "
            "of the photo is made smaller around its centre. To crop what render_preview shows, use set_crop"};
    case ParamId::angle:
        return ParamInfo{id, "angle", "Straighten", "\xC2\xB0", ParamType::Number, NumberRange{-45.0f, 45.0f, 2},
            DefaultRule::Fixed, "above 0 turns the picture clockwise. The image becomes smaller, so that no empty corner is visible",
            FIELD<&EditState::framing, &color::Framing::angle>};
    case ParamId::turn:
        return ParamInfo{id, "turn", "Turn", "\xC2\xB0", ParamType::Name,
            std::vector<std::string_view>{"0", "90", "180", "270"}, DefaultRule::Fixed,
            "clockwise, from the upright image of the camera"};
    case ParamId::spots:
        return ParamInfo{id, "spots", "Spots", "", ParamType::Spots, {}, DefaultRule::Fixed,
            "places that are repaired with another one of the same size, such as dust on the sensor. Positions are shares of the "
            "photo as the sensor recorded it, before it is turned upright. For positions in what render_preview shows, and to let "
            "the program find the source, use add_spot, change_spot and remove_spot"};
    case ParamId::local_adjustments:
        return ParamInfo{id, "local_adjustments", "Gradients", "", ParamType::LocalAdjustments, {}, DefaultRule::Fixed,
            "changes of a part of the photo, added to the global settings. Positions are shares of the photo as the sensor recorded "
            "it, before it is turned upright. For positions in what render_preview shows, use add_linear_gradient, "
            "add_radial_gradient, change_local_adjustment and remove_local_adjustment"};
    }
    return std::nullopt;
}

std::string_view nameOf(model::NoiseReduction value)
{
    switch (value)
    {
    case model::NoiseReduction::Automatic: return AUTOMATIC;
    case model::NoiseReduction::Custom: return CUSTOM;
    case model::NoiseReduction::Off: return OFF;
    }
    std::unreachable();
}

LocalSetting localSetting(ParamId id, float model::LocalSettings::* field)
{
    return {id, field, std::get<NumberRange>(findParam(id)->limits)};
}

std::vector<ParamInfo> describeAll()
{
    std::vector<ParamInfo> result;
    while (auto info = describe(ParamId(result.size())))
        result.push_back(std::move(*info));
    return result;
}
}

model::NoiseReduction toNoiseReduction(std::string_view name)
{
    return name == AUTOMATIC ? model::NoiseReduction::Automatic : name == OFF ? model::NoiseReduction::Off :
        model::NoiseReduction::Custom;
}

const std::vector<ParamInfo> & paramList()
{
    static const std::vector<ParamInfo> list = describeAll();
    return list;
}

const std::vector<LocalSetting> & localSettings()
{
    using model::LocalSettings;
    static const std::vector<LocalSetting> list{
        {ParamId::exposure, &LocalSettings::exposure, {-4.0f, 4.0f, 2}},
        localSetting(ParamId::contrast, &LocalSettings::contrast),
        localSetting(ParamId::highlights, &LocalSettings::highlights),
        localSetting(ParamId::shadows, &LocalSettings::shadows),
        localSetting(ParamId::saturation, &LocalSettings::saturation)};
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
    const ParamInfo * info = findParam(id);
    if (info && info->field)
        return info->field->read(state);
    const auto & custom = state.white_balance.custom;
    switch (id)
    {
    case ParamId::profile: return color::toString(state.profile);
    case ParamId::white_balance_mode: return std::string(custom ? CUSTOM : AS_SHOT);
    case ParamId::temperature: return custom ? std::optional<model::ParamValue>(custom->temperature) : std::nullopt;
    case ParamId::tint: return custom ? std::optional<model::ParamValue>(custom->tint) : std::nullopt;
    case ParamId::tone_curve: return state.tone.curve;
    case ParamId::noise_reduction: return std::string(nameOf(state.detail.noise_reduction));
    case ParamId::brightness_noise: return state.detail.brightness_noise;
    case ParamId::colour_noise: return state.detail.colour_noise;
    case ParamId::crop: return state.framing.crop;
    case ParamId::turn: return std::to_string(state.framing.turn);
    case ParamId::spots: return state.spots;
    case ParamId::local_adjustments: return state.local_adjustments;
    default: return std::nullopt;
    }
}
}
