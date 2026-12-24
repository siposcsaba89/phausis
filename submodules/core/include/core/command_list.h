#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <model/edit.h>
#include <model/error.h>
#include "core/history.h"
#include "core/value.h"
#include "core/workspace.h"

namespace core
{
enum class ArgumentType
{
    Integer,
    Number,
    Boolean,
    Text,
    Photo, /// text with the full real path. The client checks that the photo is in an allowed folder.
    Folder, /// the same for a folder
    Source, /// a camera, see isCameraSource(), or the same as a folder
    List,
    Object
};

struct ArgumentInfo
{
    std::string name; /// empty for the items of a list
    std::string description;
    ArgumentType type = ArgumentType::Text;
    bool required = true;
    std::optional<double> min = {};
    std::optional<double> max = {};
    std::vector<std::string_view> allowed = {}; /// names, empty: any text
    size_t min_items = 0;
    std::vector<ArgumentInfo> content = {}; /// the fields of an object, or one description for all items of a list
    std::optional<model::ParamId> param = {}; /// this argument is the value of a setting
    bool is_allowed_folders = false; /// a client that must not see all folders fills in the allowed ones when it is missing
    size_t max_items = 0; /// 0: no limit
};

inline constexpr std::string_view CAMERA_SOURCE = "camera";
/// "camera" or "camera:NAME" instead of a folder.
bool isCameraSource(std::string_view text);

using CallDone = std::function<void(model::Result<Value>)>;

struct CommandInfo
{
    /// The arguments must fit the description, so clients use run().
    using Handler = void (*)(Workspace & workspace, const Value::Object & arguments, Origin origin, CallDone done);

    std::string_view name;
    std::string_view description;
    std::vector<ArgumentInfo> arguments;
    Handler handler;
    bool read_only = false;
    bool destructive = false; /// undo cannot bring back what it removes
    bool long_running = false;
    bool needs_confirmation = false; /// a client offers it only when it can ask the user
};

/// Everything a client can do with photos, by name. Edit sessions are not in it, because they live inside one process.
const std::vector<CommandInfo> & commandList();
/// Null when there is no such command.
const CommandInfo * findCommand(std::string_view name);

/// The check of run(), for a client that must know the arguments are well-formed before it looks at the paths in them.
model::Result<void> checkCall(std::string_view command, const Value::Object & arguments);
/// Checks the arguments and runs the command. Bad arguments give an error that names them, and change nothing. The
/// completion comes from Workspace::runPending(), as for the functions in commands.h.
void run(Workspace & workspace, std::string_view command, const Value::Object & arguments, Origin origin, CallDone done);
}
