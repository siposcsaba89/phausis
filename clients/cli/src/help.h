#pragma once

#include <string>
#include <core/command_list.h>

namespace cli
{
/// Of the whole program, or of one command.
std::string helpText(const core::CommandInfo * command);
}
