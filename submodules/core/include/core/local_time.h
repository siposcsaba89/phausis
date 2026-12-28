#pragma once

#include <chrono>
#include <filesystem>
#include <optional>

/// Stands in for the time zones and clock_cast of the standard library, which Android does not have.
namespace core
{
/// What a clock on the wall shows. Empty when this computer does not know its time zone.
std::optional<std::chrono::local_seconds> toLocalTime(std::chrono::sys_seconds time);
/// The earlier time when clocks were set back and showed it twice, the moment of the change when they skipped it.
std::optional<std::chrono::sys_seconds> fromLocalTime(std::chrono::local_seconds time);
/// In UTC when this computer does not know its time zone.
std::chrono::local_seconds localNow();

std::chrono::sys_seconds toSystemTime(std::filesystem::file_time_type time);
std::filesystem::file_time_type toFileTime(std::chrono::sys_seconds time);
}
