#pragma once

#include <cstddef>
#include <functional>
#include "core/workers.h"

namespace core
{
/// Calls the function with 0 to count - 1 and returns when all calls have returned. The calling thread does a part itself
/// and never waits for a free worker, so it can be a worker of the same pool. The first exception is thrown again.
void runParallel(Workers & workers, size_t helpers, size_t count, const std::function<void(size_t)> & function);
}
