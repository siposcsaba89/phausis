#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "look_reader.h"

namespace rawio
{
struct ReadLook
{
    std::shared_ptr<const LookFile> file;
    std::filesystem::path path;
};

struct ReadLooks
{
    std::vector<ReadLook> looks; /// can hold the same look twice
    std::vector<std::string> problems;
};

/// Each path is a file or a folder with .json files.
ReadLooks readLooks(std::span<const std::filesystem::path> paths);
/// Leaves out a look when an earlier one has the same name and version, with a problem when their contents differ.
std::vector<std::shared_ptr<const LookFile>> uniqueLooks(ReadLooks & read);
}
