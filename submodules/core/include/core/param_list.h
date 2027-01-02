#pragma once

#include <optional>
#include <string_view>
#include <variant>
#include <vector>
#include <model/edit.h>

namespace core
{
inline constexpr std::string_view AS_SHOT = "as_shot";
inline constexpr std::string_view CUSTOM = "custom";
inline constexpr std::string_view AUTOMATIC = "automatic";
inline constexpr std::string_view OFF = "off";

enum class ParamType
{
    Number,
    Name, /// one of the allowed names
    Profile, /// name@version of a profile the photo can use
    Curve,
    Crop,
    Switch,
    Spots,
    LocalAdjustments
};

enum class Scale
{
    Linear,
    Logarithmic
};

struct NumberRange
{
    float min = 0.0f;
    float max = 0.0f;
    int decimals = 0; /// to show and to round what a slider gives, values can be finer
    Scale scale = Scale::Linear; /// of a slider
};

using ParamLimits = std::variant<std::monostate, NumberRange, std::vector<std::string_view>>;

enum class DefaultRule
{
    Fixed, /// the value of a new EditState
    PhotoProfile, /// the default profile of the photo
    AsShot /// calculated from the photo and the profile
};

/// Where an edit keeps a number or a switch that depends on no other setting.
struct SimpleField
{
    model::ParamValue (*read)(const model::EditState & state);
    void (*write)(model::EditState & state, const model::ParamValue & value); /// a float or a bool, as the field
};

struct ParamInfo
{
    model::ParamId id;
    std::string_view name; /// for commands and saved files
    std::string_view label;
    std::string_view unit;
    ParamType type;
    ParamLimits limits;
    DefaultRule default_rule;
    std::string_view description = {}; /// what the label does not tell
    std::optional<SimpleField> field = {}; /// empty: the setting is read and written by its own code
};

/// Every setting, in the order of ParamId.
const std::vector<ParamInfo> & paramList();
/// Null when there is no such setting.
const ParamInfo * findParam(model::ParamId id);
const ParamInfo * findParam(std::string_view name);

/// Empty for temperature and tint while the white balance is as shot.
std::optional<model::ParamValue> storedValue(const model::EditState & state, model::ParamId id);

/// A setting that a part of the photo can have. Its name, label and unit are those of the global one.
struct LocalSetting
{
    model::ParamId param;
    float model::LocalSettings::* field;
    NumberRange range;
};
const std::vector<LocalSetting> & localSettings();

/// The name must be one that noise_reduction can have.
model::NoiseReduction toNoiseReduction(std::string_view name);
}
