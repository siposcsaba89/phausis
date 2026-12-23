#include "logic/controls.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <core/edit_rules.h>
#include "logic/messages.h"

namespace desktop
{
namespace
{
struct Placement
{
    model::ParamId id;
    std::string_view section; /// the key of its title
};

constexpr std::string_view OTHER_SECTION = "section.more";

/// Only the order on the screen. A setting that is not listed appears in the last section.
constexpr Placement PLACEMENTS[] = {
    {model::ParamId::profile, ""},
    {model::ParamId::exposure, "section.light"},
    {model::ParamId::shadows, "section.light"},
    {model::ParamId::white_balance_mode, "section.colour"},
    {model::ParamId::temperature, "section.colour"},
    {model::ParamId::tint, "section.colour"},
};

std::string labelOfName(std::string_view name)
{
    std::string label(name);
    std::ranges::replace(label, '_', ' ');
    if (!label.empty() && label[0] >= 'a' && label[0] <= 'z')
        label[0] = char(label[0] - 'a' + 'A');
    return label;
}

std::string labelOf(const Texts & texts, const color::ProfileInfo & profile)
{
    return profile.id == core::APPROXIMATE_PROFILE ? texts("profile.built_in") : profile.label;
}

std::string textOf(const Texts & texts, const core::Document & document, const model::ParamValue & value)
{
    if (const auto * crop = std::get_if<color::Crop>(&value))
        return *crop == color::Crop() ? texts("crop.whole") : texts("crop.cropped");
    const auto * name = std::get_if<std::string>(&value);
    if (!name)
        return {};
    for (const color::ProfileInfo & profile : document.profiles().list())
        if (color::toString(profile.id) == *name)
            return labelOf(texts, profile);
    return *name;
}

void addProfiles(Control & control, const Texts & texts, const core::Document & document, const std::string & current)
{
    const auto profiles = document.profiles().list();
    control.missing = !std::ranges::contains(profiles, current,
        [](const color::ProfileInfo & profile) { return color::toString(profile.id); });
    if (control.missing)
        control.choices.push_back({.name = current, .label = current, .chosen = true, .note = texts("profile.missing"),
            .missing = true});
    for (const color::ProfileInfo & profile : profiles)
    {
        const std::string name = color::toString(profile.id);
        control.choices.push_back({.name = name, .label = labelOf(texts, profile), .chosen = name == current,
            .note = profile.id == document.profiles().defaultId() ? texts("profile.standard") :
                profile.provisional ? texts("profile.provisional") : ""});
    }
}

Control describe(const Texts & texts, const core::ParamInfo & info, const core::Document * document,
    const model::EditState * shown)
{
    Control control{.name = std::string(info.name), .label = settingLabel(texts, info)};
    const core::NumberRange * range = rangeOf(info);
    const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits);
    if (range)
        control.kind = ControlKind::Slider;
    else if (names)
        control.kind = ControlKind::Choice;
    else if (info.type == core::ParamType::Profile)
        control.kind = ControlKind::Menu;
    else if (info.type == core::ParamType::Curve)
        control.kind = ControlKind::Curve;

    std::optional<model::ParamValue> value;
    std::optional<model::ParamValue> standard;
    if (document && shown)
    {
        value = core::currentValue(*shown, info.id, document->profiles());
        standard = core::currentValue(core::applyPatch(*shown,
            core::resetPatch({info.id}, *shown, document->profiles()), document->profiles()), info.id,
            document->profiles());
        control.changed = *value != *standard;
    }

    if (names)
        for (const std::string_view name : *names)
            control.choices.push_back({std::string(name),
                texts.find(std::format("choice.{}.{}", info.name, name)).value_or(labelOfName(name)),
                value && *value == model::ParamValue(std::string(name))});
    else if (range && value)
    {
        const float number = std::get<float>(*value);
        control.text = formatNumber(texts, info, number);
        control.position = positionOf(*range, number);
        const float start = positionOf(*range, std::get<float>(*standard));
        control.fill_start = std::min(start, control.position);
        control.fill_size = std::abs(control.position - start);
    }
    else if (value)
        control.text = textOf(texts, *document, *value);
    if (control.kind == ControlKind::Menu && value)
        addProfiles(control, texts, *document, std::get<std::string>(*value));
    return control;
}
}

std::vector<ControlSection> describeControls(const Texts & texts, const core::Document * document,
    const model::EditState * shown)
{
    std::vector<ControlSection> sections;
    const auto add = [&](std::string_view title, const core::ParamInfo & info) {
        auto section = std::ranges::find(sections, title, &ControlSection::title);
        if (section == sections.end())
            section = sections.insert(sections.end(), ControlSection{std::string(title), {}});
        section->controls.push_back(describe(texts, info, document, shown));
        section->has_white_balance |= info.id == model::ParamId::white_balance_mode;
    };
    for (const Placement & placement : PLACEMENTS)
        if (const core::ParamInfo * info = core::findParam(placement.id))
            add(placement.section, *info);
    for (const core::ParamInfo & info : core::paramList())
        if (!std::ranges::contains(PLACEMENTS, info.id, &Placement::id))
            add(OTHER_SECTION, info);
    for (ControlSection & section : sections)
        if (!section.title.empty())
            section.title = texts(section.title);
    return sections;
}

const core::NumberRange * rangeOf(const core::ParamInfo & info)
{
    return std::get_if<core::NumberRange>(&info.limits);
}

float positionOf(const core::NumberRange & range, float value)
{
    const float inside = std::clamp(value, range.min, range.max);
    if (range.scale == core::Scale::Logarithmic)
        return std::log(inside / range.min) / std::log(range.max / range.min);
    return (inside - range.min) / (range.max - range.min);
}

float valueAt(const core::NumberRange & range, float position)
{
    const double share = std::clamp(position, 0.0f, 1.0f);
    const double value = range.scale == core::Scale::Logarithmic ?
        range.min * std::pow(double(range.max) / range.min, share) :
        range.min + share * (double(range.max) - range.min);
    const double steps = std::pow(10.0, range.decimals);
    return std::clamp(float(std::round(value * steps) / steps), range.min, range.max);
}

float nextValue(const core::NumberRange & range, float value, int direction)
{
    const double finest = std::pow(10.0, -range.decimals);
    const double step = range.scale == core::Scale::Logarithmic ? std::max(finest, std::abs(value) * 0.01) :
        range.decimals > 0 ? finest * 10.0 : finest;
    return std::clamp(float(std::round((value + direction * step) / finest) * finest), range.min, range.max);
}

std::string formatNumber(const Texts & texts, const core::ParamInfo & info, float value)
{
    const core::NumberRange * range = rangeOf(info);
    const int decimals = range ? range->decimals : 2;
    std::string text;
    if (std::abs(value) < 0.5f * std::pow(10.0f, -float(decimals)))
        text = "0";
    else
        text = texts.number(value, decimals, range && range->min < 0.0f);
    return info.unit.empty() ? text : std::format("{} {}", text, info.unit);
}

std::optional<float> parseNumber(const core::ParamInfo & info, std::string_view text)
{
    std::string number;
    for (const char c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            number += c == ',' ? '.' : c;
    const auto lower = [](std::string_view s) {
        std::string result(s);
        std::ranges::transform(result, result.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        return result;
    };
    if (const std::string unit = lower(info.unit); !unit.empty() && lower(number).ends_with(unit))
        number.resize(number.size() - unit.size());
    constexpr std::string_view LONG_MINUS = "\xE2\x88\x92";
    if (number.starts_with(LONG_MINUS))
        number.replace(0, LONG_MINUS.size(), "-");
    else if (number.starts_with('+') && !number.starts_with("+-"))
        number.erase(0, 1);

    float value = 0.0f;
    const char * end = number.data() + number.size();
    const auto [stop, error] = std::from_chars(number.data(), end, value);
    if (error != std::errc() || stop != end || !std::isfinite(value))
        return std::nullopt;
    return value;
}
}
