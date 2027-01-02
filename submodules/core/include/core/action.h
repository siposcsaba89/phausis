#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <model/edit.h>

namespace core
{
enum class Operation
{
    Original,
    SetSeveral,
    ResetSettings,
    CopySettings,
    ApplyPreset,
    WhiteBalancePoint,
    AutoWhiteBalance,
    SetCrop,
    AddSpot,
    ChangeSpot,
    RemoveSpot,
    AddLocalAdjustment,
    ChangeLocalAdjustment,
    RemoveLocalAdjustment,
    ExternalChange
};

/// What a history step did. A ParamId stands for the change of this one setting.
using Action = std::variant<Operation, model::ParamId>;

Action actionOf(const model::EditPatch & patch);

/// The name in saved files and for clients, such as set_crop or set:exposure. A released name never changes.
std::string nameOf(Action action);
/// Empty when this version does not know the name.
std::optional<Action> findAction(std::string_view name);
/// In English.
std::string labelOf(Action action);
}
