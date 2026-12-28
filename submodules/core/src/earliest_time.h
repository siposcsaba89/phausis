#pragma once

#include <algorithm>
#include <chrono>
#include <ranges>

namespace core
{
/// The first moment at which the clock shows this time or a later one. Expects at most one change of the clock within a day.
std::chrono::sys_seconds earliestTime(std::chrono::local_seconds time, const auto & toLocal)
{
    using namespace std::chrono;
    const sys_seconds as_utc(time.time_since_epoch());
    const auto candidate = [&](sys_seconds near) { return as_utc - (toLocal(near) - local_seconds(near.time_since_epoch())); };
    const auto [first, last] = std::minmax({candidate(as_utc - days(1)), candidate(as_utc + days(1))});
    if (toLocal(first) >= time)
        return first;
    const auto steps = std::views::iota(0, int((last - first).count()));
    return first + seconds(*std::ranges::partition_point(steps, [&](int step) { return toLocal(first + seconds(step)) < time; }));
}
}
