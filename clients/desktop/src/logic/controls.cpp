#include "logic/controls.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <deque>
#include <format>
#include <core/edit_rules.h>
#include <model/append.h>
#include "logic/messages.h"

namespace desktop
{
namespace
{
struct Section
{
    std::string_view id;
    std::string_view title; /// its key
    std::vector<model::ParamId> settings;
};

/// The standard order on the screen. Settings that are not listed appear in the last section.
const std::vector<Section> SECTIONS{
    {PROFILE_SECTION, "", {model::ParamId::profile}},
    {"white_balance", "setting.white_balance_mode",
        {model::ParamId::white_balance_mode, model::ParamId::temperature, model::ParamId::tint}},
    {"light", "section.light", {model::ParamId::exposure, model::ParamId::contrast, model::ParamId::highlights,
        model::ParamId::shadows, model::ParamId::whites, model::ParamId::blacks, model::ParamId::highlight_repair}},
    {CURVE_SECTION, "setting.tone_curve", {model::ParamId::tone_curve}},
    {COLOUR_SECTION, "section.colour", {model::ParamId::vibrance, model::ParamId::saturation}},
    {"detail", "section.detail", {model::ParamId::sharpening, model::ParamId::noise_reduction, model::ParamId::brightness_noise,
        model::ParamId::colour_noise}},
    {"lens", "section.lens",
        {model::ParamId::fringe_correction, model::ParamId::distortion_correction, model::ParamId::vignetting_correction}},
    {"more", "section.more", {}},
};

constexpr model::ParamId TOOL_SETTINGS[] = {model::ParamId::crop, model::ParamId::angle, model::ParamId::turn, model::ParamId::spots,
    model::ParamId::local_adjustments};

bool isListed(model::ParamId id)
{
    return std::ranges::contains(TOOL_SETTINGS, id) ||
        std::ranges::any_of(SECTIONS, [id](const Section & section) { return std::ranges::contains(section.settings, id); });
}

std::vector<model::ParamId> settingsOf(const Section & section)
{
    std::vector<model::ParamId> settings = section.settings;
    if (&section == &SECTIONS.back())
        for (const core::ParamInfo & info : core::paramList())
            if (!isListed(info.id))
                settings.push_back(info.id);
    return settings;
}

std::string labelOfName(std::string_view name)
{
    std::string label(name);
    std::ranges::replace(label, '_', ' ');
    if (!label.empty() && label[0] >= 'a' && label[0] <= 'z')
        label[0] = char(label[0] - 'a' + 'A');
    return label;
}

std::string labelOf(const Texts & texts, const core::Document & document, const color::ProfileInfo & profile)
{
    if (profile.is_natural)
        return texts("profile.natural");
    if (profile.id != core::APPROXIMATE_PROFILE)
        return profile.label;
    return texts(document.info().colours_are_approximate ? "profile.built_in_approximate" : "profile.built_in");
}

std::string textOf(const Texts & texts, const core::Document & document, const model::ParamValue & value)
{
    const auto * name = std::get_if<std::string>(&value);
    if (!name)
        return {};
    for (const color::ProfileInfo & profile : document.profiles().list())
        if (color::toString(profile.id) == *name)
            return labelOf(texts, document, profile);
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
        control.choices.push_back({.name = name, .label = labelOf(texts, document, profile), .chosen = name == current,
            .note = profile.id == document.profiles().defaultId() ? texts("profile.standard") :
                profile.provisional ? texts("profile.provisional") : ""});
    }
}

void showNumber(Control & control, const Texts & texts, const core::ParamInfo & info, float value, float standard)
{
    const core::NumberRange & range = *rangeOf(info);
    control.text = formatNumber(texts, info, value);
    control.position = positionOf(range, value);
    const float start = positionOf(range, standard);
    control.fill_start = std::min(start, control.position);
    control.fill_size = std::abs(control.position - start);
}
}

Control describeControl(const Texts & texts, const core::ParamInfo & info, const core::Document * document,
    const model::EditState * shown)
{
    Control control{.name = std::string(info.name), .label = settingLabel(texts, info)};
    const core::NumberRange * range = rangeOf(info);
    const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits);
    if (range)
        control.kind = ControlKind::Slider;
    else if (names || info.type == core::ParamType::Switch)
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
    else if (info.type == core::ParamType::Switch)
        control.choices = {{std::string(SWITCH_OFF), texts("choice.switch.off"), value && !std::get<bool>(*value)},
            {std::string(SWITCH_ON), texts("choice.switch.on"), value && std::get<bool>(*value)}};
    else if (range && value)
        showNumber(control, texts, info, std::get<float>(*value), std::get<float>(*standard));
    else if (value)
        control.text = textOf(texts, *document, *value);
    if (control.kind == ControlKind::Menu && value)
        addProfiles(control, texts, *document, std::get<std::string>(*value));
    return control;
}

std::optional<float> LocalControl::valueOf(const model::LocalAdjustment & adjustment) const
{
    if (field)
        return adjustment.settings.*field;
    const auto * radial = std::get_if<model::RadialShape>(&adjustment.shape);
    return radial ? std::optional(radial->feather * 100.0f) : std::nullopt;
}

float LocalControl::standard() const
{
    return field ? model::LocalSettings().*field : model::RadialShape().feather * 100.0f;
}

void LocalControl::set(model::LocalAdjustment & adjustment, float value) const
{
    if (field)
        adjustment.settings.*field = value;
    else if (auto * radial = std::get_if<model::RadialShape>(&adjustment.shape))
        radial->feather = value / 100.0f;
}

const std::vector<LocalControl> & localControls()
{
    static const std::vector<LocalControl> controls = [] {
        static std::deque<std::string> names;
        std::vector<LocalControl> list;
        for (const core::LocalSetting & setting : core::localSettings())
        {
            core::ParamInfo info = *core::findParam(setting.param);
            info.name = names.emplace_back(std::format("{}{}", LOCAL_PREFIX, info.name));
            info.limits = setting.range;
            list.push_back({std::move(info), setting.field});
        }
        list.push_back({{.id = model::ParamId::local_adjustments, .name = "local.feather", .label = "Feather", .unit = "%",
            .type = core::ParamType::Number, .limits = core::NumberRange{0.0f, 100.0f, 0}, .default_rule = core::DefaultRule::Fixed}});
        return list;
    }();
    return controls;
}

const LocalControl * findLocalControl(std::string_view name)
{
    const auto it = std::ranges::find(localControls(), name, [](const LocalControl & control) { return control.info.name; });
    return it == localControls().end() ? nullptr : &*it;
}

std::vector<Control> describeLocalControls(const Texts & texts, const model::LocalAdjustment & adjustment)
{
    std::vector<Control> controls;
    for (const LocalControl & local : localControls())
        if (const std::optional<float> value = local.valueOf(adjustment))
        {
            Control control{.name = std::string(local.info.name), .label = settingLabel(texts, local.info), .kind = ControlKind::Slider,
                .changed = *value != local.standard()};
            showNumber(control, texts, local.info, *value, local.standard());
            controls.push_back(std::move(control));
        }
    return controls;
}

SectionOrder standardOrder()
{
    SectionOrder ids;
    for (const Section & section : SECTIONS)
        ids.emplace_back(section.id);
    return ids;
}

std::vector<model::ParamId> settingsInOrder()
{
    std::vector<model::ParamId> settings;
    for (const Section & section : SECTIONS)
        model::append(settings, settingsOf(section));
    model::append(settings, TOOL_SETTINGS);
    return settings;
}

std::set<model::ParamId> settingsOfGroup(std::string_view id)
{
    std::set<model::ParamId> settings;
    for (const Section & section : SECTIONS)
        if (section.id == id || (section.id == PROFILE_SECTION && id == COLOUR_SECTION))
            for (const model::ParamId setting : settingsOf(section))
                settings.insert(setting);
    return settings;
}

std::vector<ControlSection> describeControls(const Texts & texts, const core::Document * document,
    const model::EditState * shown, const std::vector<std::string> & folded, const SectionOrder & order)
{
    std::vector<ControlSection> result;
    for (const std::string & id : arrangeSections(standardOrder(), order))
    {
        const Section & section = *std::ranges::find(SECTIONS, id, &Section::id);
        const std::vector<model::ParamId> settings = settingsOf(section);
        if (settings.empty())
            continue;
        ControlSection shown_section{.id = id};
        if (!section.title.empty())
        {
            shown_section.title = texts(section.title);
            shown_section.folded = std::ranges::contains(folded, section.id);
        }
        for (const model::ParamId setting : settings)
        {
            shown_section.controls.push_back(describeControl(texts, *core::findParam(setting), document, shown));
            shown_section.changed |= shown_section.controls.back().changed;
            shown_section.has_white_balance |= setting == model::ParamId::white_balance_mode;
        }
        result.push_back(std::move(shown_section));
    }
    return result;
}

void showAsMissing(std::vector<ControlSection> & sections, model::ParamId id, std::string text)
{
    for (ControlSection & section : sections)
        for (Control & control : section.controls)
            if (control.name == core::findParam(id)->name)
            {
                control.kind = ControlKind::Text;
                control.text = std::move(text);
                return;
            }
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
    constexpr std::string_view DEGREES = "\xC2\xB0";
    return info.unit.empty() ? text : std::format("{}{}{}", text, info.unit == DEGREES ? "" : " ", info.unit);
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
