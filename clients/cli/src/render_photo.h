#pragma once

#include <filesystem>
#include <model/error.h>
#include "options.h"

namespace cli
{
/// The default profiles are used when the options name none.
model::Result<void> renderPhoto(const Options & options, const std::filesystem::path & default_profiles);
}
