#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <color/profile_store.h>
#include <model/file_reader.h>

namespace rawio
{
struct ProfileFiles
{
    std::shared_ptr<const color::ProfileStore> store; /// never null
    std::vector<std::string> problems; /// one message for each file or folder that was left out
};

/// Reads profiles written by tools/profile_fit. Each path is a file or a folder with .json files. When two files have
/// the same name and version, the first one wins.
ProfileFiles readProfileFiles(const model::OpenFile & open, std::span<const std::filesystem::path> paths);
}
