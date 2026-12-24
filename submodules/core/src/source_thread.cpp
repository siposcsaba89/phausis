#include "source_thread.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>

namespace core
{
namespace
{
const std::chrono::milliseconds BETWEEN_LOOKS{50};
/// The camera needs half a second to end a read.
const std::chrono::seconds LONGEST_END{3};

class Silence
{
public:
    Silence(std::shared_ptr<const std::atomic<size_t>> progress, std::chrono::milliseconds longest) :
        m_progress(std::move(progress)), m_longest(longest)
    {
    }

    bool isTooLong()
    {
        if (!m_progress)
            return false;
        const auto now = std::chrono::steady_clock::now();
        if (const size_t seen = *m_progress; seen != m_seen)
        {
            m_seen = seen;
            m_start = now;
        }
        return now - m_start > m_longest;
    }
private:
    std::shared_ptr<const std::atomic<size_t>> m_progress;
    std::chrono::milliseconds m_longest;
    size_t m_seen = 0;
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
};

struct End
{
    std::mutex mutex;
    std::condition_variable changed;
    bool reached = false;
};
}

Services forImport(const Services & services)
{
    Services result;
    result.source = services.source;
    result.disk = services.disk;
    result.imported = services.imported;
    return result;
}

void startSourceWork(const Services & services, SourceWork work)
{
    const auto end = std::make_shared<End>();
    services.start_thread([end, work = std::move(work.work)] {
        work();
        const std::lock_guard lock(end->mutex);
        end->reached = true;
        end->changed.notify_one();
    });
    services.start_thread([end, source = std::move(work.source), stop = std::move(work.stop), give_up = std::move(work.give_up),
        ended = std::move(work.ended), silence = Silence(std::move(work.progress), work.longest_silence)]() mutable {
        std::unique_lock lock(end->mutex);
        const auto has_ended = [&] { return end->reached; };
        while (!end->changed.wait_for(lock, BETWEEN_LOOKS, has_ended) && !*stop && !silence.isTooLong()) {}
        const auto last_time = std::chrono::steady_clock::now() + LONGEST_END;
        while (!has_ended() && std::chrono::steady_clock::now() < last_time)
        {
            source->cancel();
            end->changed.wait_for(lock, BETWEEN_LOOKS, has_ended);
        }
        const bool is_free = has_ended();
        lock.unlock();
        if (!is_free)
            give_up();
        else if (ended)
            ended();
    });
}
}
