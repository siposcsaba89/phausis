#pragma once

#include <filesystem>
#include <optional>
#include <vector>
#include <core/command_list.h>
#include <core/file_system.h>
#include <core/value.h>
#include <model/error.h>

namespace common
{
/// Turns every photo and folder in the arguments into its real path, so that each file has one name for the core. With
/// allowed folders, a path that does not lead into one of them gives AccessDenied. The error does not tell whether
/// such a file exists or where a link leads. The arguments must fit the command, see core::checkCall().
model::Result<core::Value::Object> withRealPaths(const core::CommandInfo & command, core::Value::Object arguments,
    core::FileSystem & files, const std::optional<std::vector<std::filesystem::path>> & allowed);
}
