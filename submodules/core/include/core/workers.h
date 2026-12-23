#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace core
{
enum class WorkKind
{
    Save, /// overtakes waiting loads, also for images
    Load
};

class Workers
{
public:
    virtual ~Workers() = default;

    /// The work runs once on another thread and throws nothing.
    virtual void run(WorkKind kind, std::function<void()> work) = 0;
};

class WorkerThreads : public Workers
{
public:
    explicit WorkerThreads(size_t count, bool has_low_priority = false);
    /// Waits for running work and drops waiting work.
    ~WorkerThreads() override;

    void run(WorkKind kind, std::function<void()> work) override;
private:
    void loop();

    const bool m_has_low_priority;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<std::function<void()>> m_saves;
    std::deque<std::function<void()>> m_loads;
    bool m_stop = false;
    std::vector<std::jthread> m_threads;
};
}
