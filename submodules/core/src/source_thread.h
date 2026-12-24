#pragma once

#include <atomic>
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
    /// Throws nothing, and ends soon after stop unless the source hangs. It must only use the source it gets.
    std::function<void(ImportSource &)> work;
    std::function<void(const model::Error &)> give_up; /// it did not end. From now on nobody may wait for it
    std::function<void()> ended = {}; /// the source is free, and no cancel comes any more
    /// Then every call of list() and read() gives Disconnected. What the work does between the answers does not count.
    bool ends_after_silence = true;
};

/// Without the renderer, which must not live as long as a thread that hangs.
Services forImport(const Services & services);

/// Runs work that calls a source on a thread of its own, because a device can hang. Nobody waits for this thread, also not
/// at the end of the program.
void startSourceWork(const Services & services, SourceWork work);
}
