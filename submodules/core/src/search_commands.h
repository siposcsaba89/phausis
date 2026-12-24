#pragma once

#include <vector>
#include "core/command_list.h"

namespace core
{
/// The part of the command list about finding and comparing photos.
std::vector<CommandInfo> searchCommands();
/// "raw", or "jpeg" for a photo that is only for viewing.
std::string_view kindOf(const model::PhotoId & photo);
}
