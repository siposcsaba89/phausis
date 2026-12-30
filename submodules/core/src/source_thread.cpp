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

int64_t ticks()
{
    return std::chrono::steady_clock::now().time_since_epoch().count();
}

/// Knows since when the source owes an answer.
class WatchedSource final : public ImportSource
{
public:
    WatchedSource(std::shared_ptr<ImportSource> source, std::chrono::milliseconds longest_silence) :
        m_source(std::move(source)), m_longest(std::chrono::steady_clock::duration(longest_silence).count())
    {
    }

    model::Result<std::vector<std::filesystem::path>> list(const std::function<bool(SourceFile)> & on_file) override
    {
        return wait([&] {
            return m_source->list([&](SourceFile file) {
                const Answered answered(*this);
                return !m_is_silent && on_file(std::move(file));
            });
        });
    }
    model::Result<void> read(const SourceFile & file, const DataSink & sink) override
    {
        return wait([&] {
            return m_source->read(file, [&](std::string_view data) {
                const Answered answered(*this);
                return m_is_silent ? model::Result<void>(std::unexpected(silent())) : sink(data);
            });
        });
    }
    model::Result<model::StoredThumbnail> readThumbnail(const SourceFile & file) override
    {
        return wait([&] { return m_source->readThumbnail(file); });
    }
    /// It reads the copy too, so nobody knows which of the two is slow.
    model::Result<bool> isSame(const SourceFile & file, const std::filesystem::path & copy, const CopyProgress & progress) override
    {
        return m_source->isSame(file, copy, progress);
    }
    void cancel() override { m_source->cancel(); }
    std::filesystem::path folder() const override { return m_source->folder(); }
    uint64_t signsOfLife() const override { return m_source->signsOfLife(); }

    bool isWaiting() const { return m_waits_since != 0; }
    /// Only for the thread that watches.
    bool isSilent()
    {
        int64_t since = m_waits_since;
        if (const uint64_t signs = m_source->signsOfLife(); std::exchange(m_signs, signs) != signs)
        {
            if (since != 0)
                m_waits_since.compare_exchange_strong(since, ticks());
            return m_is_silent;
        }
        if (since != 0 && ticks() - since > m_longest)
            m_is_silent = true;
        return m_is_silent;
    }
    static model::Error silent()
    {
        return {model::ErrorCode::Disconnected, "the source does not answer any more"};
    }
private:
    struct Waiting
    {
        explicit Waiting(WatchedSource & watched) : source(watched) { source.m_waits_since = ticks(); }
        ~Waiting() { source.m_waits_since = 0; }
        WatchedSource & source;
    };
    struct Answered
    {
        explicit Answered(WatchedSource & watched) : source(watched) { source.m_waits_since = 0; }
        ~Answered() { source.m_waits_since = ticks(); }
        WatchedSource & source;
    };

    template <typename Function>
    auto wait(Function function) -> decltype(function())
    {
        if (m_is_silent)
            return std::unexpected(silent());
        const Waiting waiting(*this);
        auto result = function();
        if (!result && m_is_silent)
            return std::unexpected(silent());
        return result;
    }

    std::shared_ptr<ImportSource> m_source;
    int64_t m_longest;
    std::atomic<int64_t> m_waits_since = 0; /// 0 while it owes nothing
    std::atomic<bool> m_is_silent = false;
    uint64_t m_signs = 0;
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
    const auto source = std::make_shared<WatchedSource>(std::move(work.source), services.longest_silence);
    services.start_thread([end, source, work = std::move(work.work)] {
        work(*source);
        const std::lock_guard lock(end->mutex);
        end->reached = true;
        end->changed.notify_one();
    });
    services.start_thread([end, source, stop = std::move(work.stop), give_up = std::move(work.give_up), ended = std::move(work.ended),
        ends_after_silence = work.ends_after_silence] {
        std::unique_lock lock(end->mutex);
        const auto has_ended = [&] { return end->reached; };
        while (!end->changed.wait_for(lock, BETWEEN_LOOKS, has_ended) && !*stop && !(ends_after_silence && source->isSilent())) {}
        auto last_time = std::chrono::steady_clock::now() + LONGEST_END;
        while (!has_ended() && std::chrono::steady_clock::now() < last_time)
        {
            const bool finishes_a_copy = !*stop && !source->isWaiting();
            if (finishes_a_copy)
                last_time = std::chrono::steady_clock::now() + LONGEST_END;
            else
                source->cancel();
            end->changed.wait_for(lock, BETWEEN_LOOKS, has_ended);
        }
        const bool is_free = has_ended();
        lock.unlock();
        if (!is_free)
            give_up(*stop ? model::Error{model::ErrorCode::Cancelled, "it was cancelled, but the source does not answer any more"} :
                WatchedSource::silent());
        else if (ended)
            ended();
    });
}
}
