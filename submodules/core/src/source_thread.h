#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
struct SourceWork
{
    std::shared_ptr<ImportSource> source;
    std::shared_ptr<const std::atomic<bool>> stop;
    std::function<void()> work; /// throws nothing, and ends soon after stop unless the source hangs
    std::function<void()> give_up; /// it did not end. From now on nobody may wait for it
    std::function<void()> ended = {}; /// the source is free, and no cancel comes any more
    /// The work counts it up for every answer of the source. When it stands still for longest_silence, that is like stop.
    std::shared_ptr<const std::atomic<size_t>> progress = {};
    std::chrono::milliseconds longest_silence{0};
};

/// Without the renderer, which must not live as long as a thread that hangs.
Services forImport(const Services & services);

/// Runs work that calls a source on a thread of its own, because a device can hang. Nobody waits for this thread, also not
/// at the end of the program.
void startSourceWork(const Services & services, SourceWork work);
}
