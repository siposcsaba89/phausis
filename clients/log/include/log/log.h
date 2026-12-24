#pragma once

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// The log of the running program. Any thread can write. Each line is given to the system at once, so it survives a crash.
/// Without start(), or when the folder cannot be written, nothing happens.
namespace logging
{
enum class Level
{
    Info,
    Warning,
    Error
};

struct Options
{
    std::filesystem::path folder;
    std::string program; /// a short name, such as window
    bool also_to_stderr = false; /// warnings and errors
};

/// From here on a crash leaves a small file beside the log.
void start(const Options & options);
/// A log without this end belongs to a program that crashed, was killed or still runs.
void finish();

void write(Level level, std::string_view text);
/// Something about this computer. A long log repeats it, and it is part of a problem report.
void fact(const std::string & text);
std::vector<std::string> facts();

template <typename... Arguments>
void info(std::format_string<Arguments...> text, Arguments &&... arguments)
{
    write(Level::Info, std::format(text, std::forward<Arguments>(arguments)...));
}

template <typename... Arguments>
void warning(std::format_string<Arguments...> text, Arguments &&... arguments)
{
    write(Level::Warning, std::format(text, std::forward<Arguments>(arguments)...));
}

template <typename... Arguments>
void error(std::format_string<Arguments...> text, Arguments &&... arguments)
{
    write(Level::Error, std::format(text, std::forward<Arguments>(arguments)...));
}

/// Quotes show a problem report where a path ends, and the separator behind a folder that all of it is private.
std::string quoted(const std::filesystem::path & file);
std::string quotedFolder(const std::filesystem::path & folder);
}
