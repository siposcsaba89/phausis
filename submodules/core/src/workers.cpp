#include "core/workers.h"

#include <utility>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace core
{
WorkerThreads::WorkerThreads(size_t count, bool has_low_priority) : m_has_low_priority(has_low_priority)
{
    for (size_t i = 0; i < count; ++i)
        m_threads.emplace_back([this] { loop(); });
}

WorkerThreads::~WorkerThreads()
{
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_changed.notify_all();
    m_threads.clear();
}

void WorkerThreads::run(WorkKind kind, std::function<void()> work)
{
    {
        const std::lock_guard lock(m_mutex);
        (kind == WorkKind::Save ? m_saves : m_loads).push_back(std::move(work));
    }
    m_changed.notify_one();
}

void WorkerThreads::loop()
{
#ifdef _WIN32
    if (m_has_low_priority)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#endif
    std::unique_lock lock(m_mutex);
    for (;;)
    {
        m_changed.wait(lock, [this] { return m_stop || !m_saves.empty() || !m_loads.empty(); });
        if (m_stop)
            return;
        auto & queue = m_saves.empty() ? m_loads : m_saves;
        std::function<void()> work = std::move(queue.front());
        queue.pop_front();
        lock.unlock();
        work();
        work = nullptr;
        lock.lock();
    }
}
}
