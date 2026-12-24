#pragma once

#include <filesystem>
#include <string_view>
#include "log/log.h"

namespace logging
{
inline constexpr std::string_view END = "The program has ended normally", TOLD = "The unexpected end was told to the user";
inline constexpr std::string_view WINDOW = "window";

/// Adds a line to the log of another process.
void appendTo(const std::filesystem::path & log, Level level, std::string_view text);
}
