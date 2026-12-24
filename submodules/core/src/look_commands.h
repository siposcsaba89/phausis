#pragma once

#include <vector>
#include "core/command_list.h"
#include "core/looks.h"

namespace core
{
/// The part of the command list about the looks of cameras.
std::vector<CommandInfo> lookCommands();

/// The result of learn_look, with its state.
Value::Object describeLearnedLook(const LearnedLook & learned);
}
