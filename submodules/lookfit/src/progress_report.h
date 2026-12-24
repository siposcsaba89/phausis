#pragma once

#include <cstddef>
#include <mutex>
#include <model/look_fit.h>

namespace lookfit
{
/// Counts the finished parts of one step, from any thread.
class ProgressReport
{
public:
    ProgressReport(const model::LookProgressFunction & function, model::LookStep step, size_t total, float begin, float share) :
        m_function(function), m_step(step), m_total(total), m_begin(begin), m_share(share)
    {
    }

    void finishOne()
    {
        const std::lock_guard lock(m_mutex);
        ++m_done;
        if (m_function)
            m_function({m_step, m_done, m_total, m_begin + m_share * float(m_done) / float(m_total)});
    }
private:
    const model::LookProgressFunction & m_function;
    model::LookStep m_step;
    size_t m_total;
    float m_begin, m_share;
    std::mutex m_mutex;
    size_t m_done = 0;
};
}
