#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <core/command_list.h>
#include <core/value.h>
#include <model/error.h>

namespace cli
{
/// Which folders AI programs may use. Only the user decides this, so these commands are not in the list of the core.
inline constexpr std::string_view LIST_MCP_FOLDERS = "mcp_folders", ALLOW_MCP_FOLDER = "mcp_allow",
    REMOVE_MCP_FOLDER = "mcp_remove";

/// It needs no photos and works while another PixelLight program runs.
inline constexpr std::string_view PROBLEM_REPORT = "problem_report";

/// Not for AI programs: a backup has private data, and restoring brings in the files of anybody.
inline constexpr std::string_view BACK_UP = "back_up", RESTORE_BACKUP = "restore_backup";

/// The option for commands that need the word of the user.
inline constexpr std::string_view CONFIRMATION = "yes";

struct Call
{
    const core::CommandInfo * command = nullptr; /// null: help about everything
    core::Value::Object arguments;
    bool help = false;
    bool json = false;
    bool confirmed = false;
    std::string output; /// file for the picture in a result
};

struct Option
{
    const core::ArgumentInfo * argument;
    const core::ArgumentInfo * parent = nullptr; /// the object that gets the value
};

/// The commands of the core and those only for the user.
std::vector<const core::CommandInfo *> allCommands();
/// One for each argument. An object without required fields, such as the settings of a photo, gives one for each field.
std::vector<Option> optionsOf(const core::CommandInfo & command);

/// Reads "COMMAND VALUE ... --option VALUE ...". Values without an option fill the required arguments in their order.
model::Result<Call> parseCall(const std::vector<std::string> & words);
}
