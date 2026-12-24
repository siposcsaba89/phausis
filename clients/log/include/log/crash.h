#pragma once

#include <optional>

namespace logging
{
/// A crashed program starts itself once more to write the crash file, because a healthy process can do that safely. Every
/// main() calls this first and returns the exit code if there is one.
std::optional<int> writeCrashFile();
}
