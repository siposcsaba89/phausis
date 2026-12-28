#pragma once

#include <filesystem>
#include <string_view>
#include <vector>

/// The names are date_time_program_process, so they sort by time. A long log has its older half in a second file ".1.log",
/// and a crash file has the name of its log.
namespace logging
{
inline constexpr std::string_view LOG_ENDING = ".log";
#ifdef _WIN32
inline constexpr std::string_view CRASH_ENDING = ".dmp";
#else
inline constexpr std::string_view CRASH_ENDING = ".crash"; /// a text with the place of the crash and the calls that led to it
#endif

/// The newest first. Without a program those of all programs.
std::vector<std::filesystem::path> filesIn(const std::filesystem::path & folder, std::string_view ending, std::string_view program = {});
/// Removes the older ones. Both files of a long log count as one.
void keepNewest(const std::filesystem::path & folder, std::string_view ending, std::string_view program, size_t count);

/// The logs of programs that have ended without finish(). Each is given only once. For the command line and MCP only
/// crashes count, because it is normal to stop them.
std::vector<std::filesystem::path> takeUnexpectedEnds(const std::filesystem::path & folder);
}
