#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <model/edit.h>
#include <model/error.h>

namespace cli
{
struct Options
{
    std::filesystem::path input;
    std::filesystem::path output;
    std::optional<std::filesystem::path> profiles;
    std::optional<int32_t> width;
    std::vector<std::pair<model::ParamId, model::ParamValue>> settings;
};

model::Result<Options> parseOptions(const std::vector<std::filesystem::path> & arguments);
std::string usage();
}
