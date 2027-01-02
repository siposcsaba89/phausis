#pragma once

#include <vector>
#include <core/command_list.h>

namespace core
{
/// The part of the command list about the gradients.
std::vector<CommandInfo> localAdjustmentCommands();
}
