#include "logic/history_list.h"

#include <algorithm>
#include <format>
#include "logic/controls.h"
#include "logic/messages.h"

namespace desktop
{
namespace
{
using core::Operation;
using model::EditState;
using model::ParamId;

constexpr size_t MOST_VALUES = 3;

/// Custom white balance and noise reduction show in their numbers, the others only in the choice.
bool saysNothing(const EditState & state, ParamId id)
{
    const bool custom_noise = state.detail.noise_reduction == model::NoiseReduction::Custom;
    switch (id)
    {
    case ParamId::white_balance_mode: return state.white_balance.custom.has_value();
    case ParamId::temperature:
    case ParamId::tint: return !state.white_balance.custom;
    case ParamId::noise_reduction: return custom_noise;
    case ParamId::brightness_noise:
    case ParamId::colour_noise: return !custom_noise;
    default: return false;
    }
}

std::vector<ParamId> changedSettings(const EditState & before, const EditState & after)
{
    std::vector<ParamId> settings = settingsInOrder();
    std::erase_if(settings, [&](ParamId id) {
        return saysNothing(after, id) || core::storedValue(before, id) == core::storedValue(after, id);
    });
    return settings;
}

std::string valueText(const Texts & texts, const core::Document & document, const EditState & state, ParamId id)
{
    const core::ParamInfo & info = *core::findParam(id);
    const std::string label = settingLabel(texts, info);
    const std::optional<model::ParamValue> value = core::storedValue(state, id);
    if (const auto * number = value ? std::get_if<float>(&*value) : nullptr)
        return std::format("{} {}", label, formatNumber(texts, info, *number));
    const Control control = describeControl(texts, info, &document, &state);
    const auto choice = std::ranges::find_if(control.choices, &ControlChoice::chosen);
    if (choice == control.choices.end())
        return label;
    return info.unit.empty() ? std::format("{}: {}", label, choice->label) : std::format("{} {}{}", label, choice->label, info.unit);
}

std::string severalText(const Texts & texts, const core::Document & document, const EditState & state, const std::vector<ParamId> & settings)
{
    const size_t shown = settings.size() > MOST_VALUES ? MOST_VALUES - 1 : settings.size();
    std::string list;
    for (size_t i = 0; i < shown; ++i)
        list += (i == 0 ? "" : ", ") + valueText(texts, document, state, settings[i]);
    return shown == settings.size() ? list :
        texts("history.more", {{"list", list}, {"count", texts.count(settings.size() - shown)}});
}
}

std::string stepText(const Texts & texts, const core::Document & document, size_t position)
{
    const std::vector<core::HistoryEntry> & entries = document.history().entries();
    const core::HistoryEntry & step = entries[position];
    const std::string label = stepLabel(texts, &step);
    if (!step.action || position == 0)
        return label;
    if (const auto * id = std::get_if<ParamId>(&*step.action))
        return valueText(texts, document, *step.state, *id);
    const Operation operation = std::get<Operation>(*step.action);
    if (operation == Operation::WhiteBalancePoint || operation == Operation::AutoWhiteBalance)
    {
        const auto & custom = step.state->white_balance.custom;
        return !custom ? label : std::format("{} {}, {}", label,
            formatNumber(texts, *core::findParam(ParamId::temperature), custom->temperature),
            formatNumber(texts, *core::findParam(ParamId::tint), custom->tint));
    }
    const bool lost_step_before = position == 1 && entries.size() > core::History::MAX_EDITS;
    if (lost_step_before)
        return label;
    const std::vector<ParamId> changed = changedSettings(*entries[position - 1].state, *step.state);
    if (operation == Operation::ResetSettings && changed.size() == 1)
        return texts("history.reset", {{"setting", settingLabel(texts, *core::findParam(changed.front()))}});
    if ((operation == Operation::SetSeveral || operation == Operation::SetCrop) && !changed.empty())
        return severalText(texts, document, *step.state, changed);
    return label;
}

std::vector<MenuItem> historyItems(const Texts & texts, const core::Document & document, const std::function<void(size_t)> & go)
{
    const core::History & history = document.history();
    std::vector<MenuItem> items;
    for (size_t position = history.entries().size(); position-- > 0;)
        items.push_back({.label = stepText(texts, document, position),
            .action = [go, position] { go(position); },
            .keys = history.entries()[position].actor == core::Actor::Ai ? texts("history.ai") : std::string(),
            .starts_group = position == 0,
            .is_chosen = position == history.position(),
            .is_undone = position > history.position()});
    return items;
}
}
