#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <model/error.h>

namespace core
{
/// A name for a new file or folder that is allowed on every system. The ending is what comes behind it.
model::Result<std::filesystem::path> checkedName(const std::string & name, std::string_view ending = {});
}
