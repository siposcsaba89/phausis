#include <core/local_time.h>

#include <ctime>
#include <stdexcept>
#include <earliest_time.h>

namespace core
{
#if __cpp_lib_chrono >= 201907L
std::optional<std::chrono::local_seconds> toLocalTime(std::chrono::sys_seconds time)
try
{
    return std::chrono::current_zone()->to_local(time);
}
catch (const std::runtime_error &)
{
    return std::nullopt;
}

std::optional<std::chrono::sys_seconds> fromLocalTime(std::chrono::local_seconds time)
try
{
    return std::chrono::current_zone()->to_sys(time, std::chrono::choose::earliest);
}
catch (const std::runtime_error &)
{
    return std::nullopt;
}

std::chrono::sys_seconds toSystemTime(std::filesystem::file_time_type time)
{
    return std::chrono::floor<std::chrono::seconds>(std::chrono::clock_cast<std::chrono::system_clock>(time));
}

std::filesystem::file_time_type toFileTime(std::chrono::sys_seconds time)
{
    return std::chrono::time_point_cast<std::filesystem::file_time_type::duration>(
        std::chrono::clock_cast<std::filesystem::file_time_type::clock>(time));
}
#else
namespace
{
std::chrono::local_seconds shownAt(std::chrono::sys_seconds time)
{
    const std::time_t value = std::chrono::system_clock::to_time_t(time);
    std::tm shown{};
    if (!::localtime_r(&value, &shown))
        return std::chrono::local_seconds(time.time_since_epoch());
    return std::chrono::local_seconds(std::chrono::seconds(::timegm(&shown)));
}
}

std::optional<std::chrono::local_seconds> toLocalTime(std::chrono::sys_seconds time)
{
    return shownAt(time);
}

std::optional<std::chrono::sys_seconds> fromLocalTime(std::chrono::local_seconds time)
{
    return earliestTime(time, shownAt);
}

std::chrono::sys_seconds toSystemTime(std::filesystem::file_time_type time)
{
    return std::chrono::floor<std::chrono::seconds>(std::filesystem::file_time_type::clock::to_sys(time));
}

std::filesystem::file_time_type toFileTime(std::chrono::sys_seconds time)
{
    return std::filesystem::file_time_type::clock::from_sys(time);
}
#endif

std::chrono::local_seconds localNow()
{
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return toLocalTime(now).value_or(std::chrono::local_seconds(now.time_since_epoch()));
}
}
