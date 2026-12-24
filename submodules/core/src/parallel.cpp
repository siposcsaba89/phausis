#include "core/parallel.h"

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>

namespace core
{
namespace
{
class Loop
{
public:
    Loop(size_t count, const std::function<void(size_t)> & function) : m_count(count), m_function(&function) {}

    void help()
    {
        std::unique_lock lock(m_mutex);
        while (m_next < m_count)
        {
            const size_t index = m_next++;
            ++m_active;
            lock.unlock();
            std::exception_ptr problem;
            try
            {
                (*m_function)(index);
            }
            catch (...)
            {
                problem = std::current_exception();
            }
            lock.lock();
            --m_active;
            if (problem)
            {
                m_next = m_count;
                m_problem = m_problem ? m_problem : problem;
            }
        }
        if (m_active == 0)
            m_ended.notify_all();
    }

    void wait()
    {
        std::unique_lock lock(m_mutex);
        m_ended.wait(lock, [this] { return m_next >= m_count && m_active == 0; });
        if (m_problem)
            std::rethrow_exception(m_problem);
    }
private:
    const size_t m_count;
    const std::function<void(size_t)> * m_function; /// only valid while calls are left
    std::mutex m_mutex;
    std::condition_variable m_ended;
    size_t m_next = 0;
    size_t m_active = 0;
    std::exception_ptr m_problem;
};
}

void runParallel(Workers & workers, size_t helpers, size_t count, const std::function<void(size_t)> & function)
{
    const auto loop = std::make_shared<Loop>(count, function);
    for (size_t i = 1; i < std::min(count, helpers + 1); ++i)
        workers.run(WorkKind::Load, [loop] { loop->help(); });
    loop->help();
    loop->wait();
}
}
