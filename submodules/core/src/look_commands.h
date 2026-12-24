#pragma once

#include <vector>
#include "core/command_list.h"
#include "core/looks.h"

namespace core
{
/// The part of the command list about the looks of cameras.
std::vector<CommandInfo> lookCommands();

/// The results of learn_look and check_look_photos, with their state.
Value::Object describeLearnedLook(const LearnedLook & learned);
Value::Object describeLookPhotos(const CheckedLookPhotos & checked);
}
