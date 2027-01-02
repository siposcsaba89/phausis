#include "core/action.h"

#include "core/param_list.h"

namespace core
{
namespace
{
constexpr std::string_view SET = "set:";

struct OperationInfo
{
    std::string_view name;
    std::string_view label;
};

/// The compiler rejects this file when an Operation is missing here.
std::optional<OperationInfo> describe(Operation operation)
{
    switch (operation)
    {
    case Operation::Original: return OperationInfo{"original", "Original"};
    case Operation::SetSeveral: return OperationInfo{"set_several", "Several settings"};
    case Operation::ResetSettings: return OperationInfo{"reset_settings", "Reset settings"};
    case Operation::CopySettings: return OperationInfo{"copy_settings", "Copy settings"};
    case Operation::ApplyPreset: return OperationInfo{"apply_preset", "Preset"};
    case Operation::WhiteBalancePoint: return OperationInfo{"white_balance_point", "White balance"};
    case Operation::AutoWhiteBalance: return OperationInfo{"auto_white_balance", "White balance"};
    case Operation::SetCrop: return OperationInfo{"set_crop", "Crop"};
    case Operation::AddSpot: return OperationInfo{"add_spot", "Add spot"};
    case Operation::ChangeSpot: return OperationInfo{"change_spot", "Change spot"};
    case Operation::RemoveSpot: return OperationInfo{"remove_spot", "Remove spot"};
    case Operation::AddLocalAdjustment: return OperationInfo{"add_local_adjustment", "Add gradient"};
    case Operation::ChangeLocalAdjustment: return OperationInfo{"change_local_adjustment", "Change gradient"};
    case Operation::RemoveLocalAdjustment: return OperationInfo{"remove_local_adjustment", "Remove gradient"};
    case Operation::ExternalChange: return OperationInfo{"external_change", "External change"};
    }
    return std::nullopt;
}
}

Action actionOf(const model::EditPatch & patch)
{
    if (patch.values.size() == 1)
        return patch.values.begin()->first;
    return Operation::SetSeveral;
}

std::string nameOf(Action action)
{
    if (const auto * id = std::get_if<model::ParamId>(&action))
        return std::string(SET).append(findParam(*id)->name);
    return std::string(describe(std::get<Operation>(action))->name);
}

std::optional<Action> findAction(std::string_view name)
{
    if (name.starts_with(SET))
    {
        const ParamInfo * info = findParam(name.substr(SET.size()));
        return info ? std::optional<Action>(info->id) : std::nullopt;
    }
    for (int i = 0; const auto info = describe(Operation(i)); ++i)
        if (info->name == name)
            return Operation(i);
    return std::nullopt;
}

std::string labelOf(Action action)
{
    if (const auto * id = std::get_if<model::ParamId>(&action))
        return std::string(findParam(*id)->label);
    return std::string(describe(std::get<Operation>(action))->label);
}
}
