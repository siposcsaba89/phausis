#include "catch_crashes.h"
#include "log/crash.h"

namespace logging
{
void catchCrashes(const std::filesystem::path &)
{
}

std::optional<int> writeCrashFile()
{
    return std::nullopt;
}
}
