#pragma once

#include <vector>
#include "core/command_list.h"

namespace core
{
/// The part of the command list about moving, renaming and deleting files and folders.
std::vector<CommandInfo> fileCommands();
}
