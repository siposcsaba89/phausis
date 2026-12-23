#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <core/document.h>
#include <core/param_list.h>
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

struct ControlSection
{
    std::string title;
    std::vector<Control> controls;
    bool has_white_balance = false;

    bool operator==(const ControlSection &) const = default;
};

/// Every setting of the core. Without a document the controls have no values.
std::vector<ControlSection> describeControls(const Texts & texts, const core::Document * document,
    const model::EditState * shown);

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
