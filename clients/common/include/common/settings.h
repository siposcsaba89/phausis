#pragma once

#include <filesystem>
#include <vector>
#include <core/file_system.h>
#include <model/error.h>

namespace common
{
struct Settings
{
    /// Real paths of the folders that AI programs can use through MCP. Empty: none.
    std::vector<std::filesystem::path> mcp_folders;
};

/// The settings of all PixelLight programs of this user.
std::filesystem::path defaultSettingsFile();
/// A missing file gives the defaults, a damaged one an error.
model::Result<Settings> readSettings(core::FileSystem & files, const std::filesystem::path & file);
/// Keeps what other versions have stored in the file.
model::Result<void> writeSettings(core::FileSystem & files, const std::filesystem::path & file,
    const Settings & settings);
}
