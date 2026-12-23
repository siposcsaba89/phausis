#include "core/workers.h"

#include <utility>

namespace core
{
WorkerThreads::WorkerThreads(size_t count)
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
