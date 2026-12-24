#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <model/error.h>
#include "core/workspace.h"

namespace core
{
/// The folders directly in a folder, sorted by name, without links to other places.
void listFolders(Workspace & workspace, std::filesystem::path folder,
    std::function<void(model::Result<std::vector<std::filesystem::path>>)> done);
/// Makes a folder in an existing one and returns its path. AlreadyExists when a file or folder has this name.
void createFolder(Workspace & workspace, std::filesystem::path parent, std::string name,
    std::function<void(model::Result<std::filesystem::path>)> done);
/// A folder with content stays and gives NotEmpty. Hidden files are content too.
void deleteEmptyFolder(Workspace & workspace, std::filesystem::path folder, std::function<void(model::Result<void>)> done);
}
