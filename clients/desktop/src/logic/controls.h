#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <core/document.h>
#include <core/param_list.h>
#include "logic/section_order.h"
#include "logic/texts.h"

namespace desktop
{
enum class ControlKind
{
    Slider,
    Choice,
    Menu, /// a choice from a longer list
    Curve,
    Text /// shows the value only
};

struct ControlChoice
{
    std::string name;
    std::string label;
    bool chosen = false;
    std::string note;
    bool missing = false; /// chosen earlier, but it does not exist now

    bool operator==(const ControlChoice &) const = default;
};

/// What a window shows for one setting. Everything in it comes from the parameter list and the photo.
struct Control
{
    std::string name;
    std::string label;
    ControlKind kind = ControlKind::Text;
    std::string text;
    float position = 0.0f; /// of a slider, 0 to 1
    float fill_start = 0.0f; /// the part of the rail between the default and the value
    float fill_size = 0.0f;
    bool changed = false;
    bool missing = false; /// the value cannot be used now
    std::vector<ControlChoice> choices;

    bool operator==(const Control &) const = default;
};

inline constexpr std::string_view CURVE_SECTION = "curve";
inline constexpr std::string_view COLOUR_SECTION = "colour";
inline constexpr std::string_view PROFILE_SECTION = "profile";
/// The choices of a setting that is on or off.
inline constexpr std::string_view SWITCH_ON = "on";
inline constexpr std::string_view SWITCH_OFF = "off";

struct ControlSection
{
    std::string id; /// stored in the settings of the user, so it never changes
    std::string title; /// empty for a section that never folds
    std::vector<Control> controls;
    bool folded = false;
    bool changed = false; /// at least one of its settings
    bool has_white_balance = false;

    bool operator==(const ControlSection &) const = default;
};

SectionOrder standardOrder();
/// Every setting in the standard order of the panel, those of the tools at the end.
std::vector<model::ParamId> settingsInOrder();

/// Of a section that is shown alone: the profile has no title, so it belongs to the colours then.
std::set<model::ParamId> settingsOfGroup(std::string_view id);

/// Every setting of the core except those of the tools, in the order on the screen. Without a document the controls
/// have no values. Unknown names in the list of folded sections are ignored.
std::vector<ControlSection> describeControls(const Texts & texts, const core::Document * document,
    const model::EditState * shown, const std::vector<std::string> & folded = {},
    const SectionOrder & order = {});

Control describeControl(const Texts & texts, const core::ParamInfo & info, const core::Document * document,
    const model::EditState * shown);

inline constexpr std::string_view LOCAL_PREFIX = "local.";

/// A number of one gradient. Its name begins with "local.", so it is no setting of the core.
struct LocalControl
{
    core::ParamInfo info; /// the id is that of the global setting
    float model::LocalSettings::* field = nullptr; /// null for the feather, in percent

    /// Empty when this shape does not have it.
    std::optional<float> valueOf(const model::LocalAdjustment & adjustment) const;
    float standard() const;
    void set(model::LocalAdjustment & adjustment, float value) const;
};
const std::vector<LocalControl> & localControls();
/// Null when there is no such control.
const LocalControl * findLocalControl(std::string_view name);
std::vector<Control> describeLocalControls(const Texts & texts, const model::LocalAdjustment & adjustment);

/// Shows this text in place of the choices, for a setting that can do nothing for the photo.
void showAsMissing(std::vector<ControlSection> & sections, model::ParamId id, std::string text);

/// Null for settings that are not numbers.
const core::NumberRange * rangeOf(const core::ParamInfo & info);
float positionOf(const core::NumberRange & range, float value);
/// Rounded to the decimals of the setting.
float valueAt(const core::NumberRange & range, float position);
/// One press of an arrow key.
float nextValue(const core::NumberRange & range, float value, int direction);

std::string formatNumber(const Texts & texts, const core::ParamInfo & info, float value);
/// Accepts a decimal comma or point in every language, and the unit. Empty when the text is not a number.
std::optional<float> parseNumber(const core::ParamInfo & info, std::string_view text);
}
