#include "core/command_list.h"

#include <algorithm>
#include <format>
#include <utility>
#include "command_support.h"
#include "edit_commands.h"
#include "file_commands.h"
#include "import_commands.h"
#include "job_commands.h"
#include "look_commands.h"
#include "photo_commands.h"
#include "preset_commands.h"
#include "search_commands.h"
#include "spot_commands.h"
#include <local_adjustment_commands.h>
#include "text.h"
#include <model/append.h>

namespace core
{
const std::vector<CommandInfo> & commandList()
{
    static const std::vector<CommandInfo> list = [] {
        std::vector<CommandInfo> all = photoCommands();
        model::append(all, editCommands());
        model::append(all, groupCommands());
        model::append(all, pictureCommands());
        model::append(all, fileCommands());
        model::append(all, jobCommands());
        model::append(all, spotCommands());
        model::append(all, localAdjustmentCommands());
        model::append(all, presetCommands());
        model::append(all, lookCommands());
        model::append(all, searchCommands());
        model::append(all, importCommands());
        return all;
    }();
    return list;
}

const CommandInfo * findCommand(std::string_view name)
{
    const auto it = std::ranges::find(commandList(), name, &CommandInfo::name);
    return it == commandList().end() ? nullptr : &*it;
}

model::Result<void> checkCall(std::string_view command, const Value::Object & arguments)
{
    const CommandInfo * info = findCommand(command);
    return info ? checkArguments(info->arguments, arguments) :
        std::unexpected(model::Error{model::ErrorCode::NotFound,
            std::format("there is no command {}", safeText(command, MAX_TEXT))});
}

void run(Workspace & workspace, std::string_view command, const Value::Object & arguments, Origin origin, CallDone done)
{
    const auto checked = checkCall(command, arguments);
    if (checked)
        return findCommand(command)->handler(workspace, arguments, origin, std::move(done));
    workspace.submit({}, [error = checked.error()](Command & command) { command.finish(std::unexpected(error)); },
        withChange(std::move(done)));
}
}
