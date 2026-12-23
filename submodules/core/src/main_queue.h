#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

namespace core
{
/// The only part of the core that several threads use.
class MainQueue
{
public:
    explicit MainQueue(std::function<void()> wake);

    void post(std::function<void()> function);
    void wake();
    /// Empty when nothing waits.
    std::function<void()> take();
    bool isEmpty() const;
    void waitUntilNotEmpty();
    /// Later functions are dropped, and nobody is woken any more.
    void close();
private:
    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<std::function<void()>> m_functions;
    std::function<void()> m_wake;
    bool m_closed = false;
};
}
