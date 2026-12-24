#pragma once

#include <vector>
#include "core/command_list.h"

namespace core
{
/// The part of the command list about finding photos in a folder and what is known about them.
std::vector<CommandInfo> photoCommands();
/// The part of the command list about pictures made from photos.
std::vector<CommandInfo> pictureCommands();
}
