#include "main_queue.h"

#include <utility>

namespace core
{
MainQueue::MainQueue(std::function<void()> wake) :
    m_wake(std::move(wake))
{
}

void MainQueue::post(std::function<void()> function)
{
    const std::lock_guard lock(m_mutex);
    if (m_closed)
        return;
    m_functions.push_back(std::move(function));
    m_changed.notify_one();
    if (m_wake)
        m_wake();
}

void MainQueue::wake()
{
    const std::lock_guard lock(m_mutex);
    if (m_wake && !m_closed)
        m_wake();
}

std::function<void()> MainQueue::take()
{
    const std::lock_guard lock(m_mutex);
    if (m_functions.empty())
        return nullptr;
    std::function<void()> function = std::move(m_functions.front());
    m_functions.pop_front();
    return function;
}

bool MainQueue::isEmpty() const
{
    const std::lock_guard lock(m_mutex);
    return m_functions.empty();
}

void MainQueue::waitUntilNotEmpty()
{
    std::unique_lock lock(m_mutex);
    m_changed.wait(lock, [this] { return !m_functions.empty(); });
}

void MainQueue::close()
{
    std::deque<std::function<void()>> dropped;
    const std::lock_guard lock(m_mutex);
    m_closed = true;
    dropped.swap(m_functions);
}
}
