#include "core/import_thumbnails.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include "exceptions.h"
#include "source_thread.h"

namespace core
{
struct ImportThumbnails::State
{
    std::shared_ptr<ImportSource> source;
    OnThumbnail on_thumbnail;
    std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);

    std::mutex mutex;
    std::vector<Wanted> waiting; /// the most important last
    std::optional<size_t> current;
    std::set<size_t> on_the_way; /// read, but not taken() yet
    bool is_running = false;
    size_t run_number = 0;
    std::function<void(bool)> on_free;
    bool is_closed = false; /// only for the main thread

    void run(ImportSource & source)
    {
        while (const auto next = takeNext())
        {
            auto thumbnail = withoutExceptions([&] { return read(source, next->files); });
            if (*stop)
                continue;
            {
                const std::lock_guard lock(mutex);
                on_the_way.insert(next->photo);
            }
            on_thumbnail(next->photo, std::move(thumbnail));
        }
    }

    std::optional<Wanted> takeNext()
    {
        const std::lock_guard lock(mutex);
        current.reset();
        is_running = !waiting.empty() && !*stop;
        if (!is_running)
            return std::nullopt;
        Wanted next = std::move(waiting.back());
        waiting.pop_back();
        current = next.photo;
        return next;
    }

    model::Result<model::StoredThumbnail> read(ImportSource & source, const std::vector<SourceFile> & files)
    {
        model::Result<model::StoredThumbnail> thumbnail = std::unexpected(model::Error{model::ErrorCode::NotFound, "no file"});
        for (const SourceFile & file : files)
            if (!thumbnail && !*stop)
                thumbnail = source.readThumbnail(file);
        return thumbnail;
    }

    void answer(size_t run, bool is_free)
    {
        std::unique_lock lock(mutex);
        if (run != run_number)
            return;
        const auto answer = std::exchange(on_free, nullptr);
        lock.unlock();
        if (answer)
            answer(is_free);
    }
};

ImportThumbnails::ImportThumbnails(Workspace & workspace, std::shared_ptr<ImportSource> source, OnThumbnail on_thumbnail) :
    m_workspace(workspace), m_state(std::make_shared<State>())
{
    m_state->source = std::move(source);
    m_state->on_thumbnail = std::move(on_thumbnail);
}

ImportThumbnails::~ImportThumbnails()
{
    m_state->is_closed = true;
    const std::lock_guard lock(m_state->mutex);
    m_state->waiting.clear();
    // A cancel without a call could end the next one of somebody else.
    if (m_state->is_running)
        *m_state->stop = true;
}

void ImportThumbnails::want(std::vector<Wanted> photos)
{
    size_t run = 0;
    {
        const std::lock_guard lock(m_state->mutex);
        std::erase_if(photos, [&](const Wanted & photo) {
            return m_state->current == photo.photo || m_state->on_the_way.contains(photo.photo);
        });
        std::ranges::reverse(photos);
        m_state->waiting = std::move(photos);
        if (m_state->is_running || m_state->waiting.empty() || *m_state->stop)
            return;
        m_state->is_running = true;
        run = ++m_state->run_number;
    }
    startSourceWork(m_workspace.services(), {m_state->source, m_state->stop, [state = m_state](ImportSource & source) { state->run(source); },
        [state = m_state, run](const model::Error &) { state->answer(run, false); }, [state = m_state, run] { state->answer(run, true); },
        false});
}

void ImportThumbnails::taken(size_t photo)
{
    const std::lock_guard lock(m_state->mutex);
    m_state->on_the_way.erase(photo);
}

void ImportThumbnails::finish(std::function<void(bool is_free)> done)
{
    {
        const std::lock_guard lock(m_state->mutex);
        m_state->waiting.clear();
        if (m_state->is_running)
        {
            m_state->on_free = m_workspace.onMainThread<bool>([state = m_state, done](bool is_free) {
                if (!state->is_closed)
                    done(is_free);
            });
            *m_state->stop = true;
            return;
        }
    }
    done(true);
}
}
