#include "logic/thumbnail_loader.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <unordered_set>
#include <utility>
#include <SDL3/SDL_thread.h>
#include <core/picture_tools.h>
#include <log/log.h>

namespace desktop
{
namespace
{
constexpr int JPEG_QUALITY = 88;
/// The renderer holds a whole photo in graphics memory for each.
constexpr int MOST_RENDERING = 2;
constexpr int MOST_NOTES = 50; /// about photos without a thumbnail

template <typename Function>
auto withoutExceptions(Function function) -> decltype(function())
{
    try
    {
        return function();
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, error.what()});
    }
}

}

Thumbnail withHalf(model::Image image)
{
    model::Image half = core::halved(image);
    return {std::move(image), std::move(half)};
}

model::Result<Thumbnail> prepared(model::StoredThumbnail stored)
{
    return withoutExceptions([&]() -> model::Result<Thumbnail> {
        return withHalf(core::upright(core::reduced(core::withoutBars(std::move(stored.image)), ThumbnailLoader::SIZE),
            stored.orientation));
    });
}

struct ThumbnailLoader::State
{
    struct Rendered
    {
        ThumbnailJob job;
        model::Image image;
    };

    ThumbnailServices services;
    std::function<void()> on_ready;

    mutable std::mutex mutex;
    std::condition_variable changed;
    bool stop = false;
    std::vector<ThumbnailJob> waiting; /// the most important last
    std::deque<FactsJob> waiting_facts;
    std::vector<catalog::FileStamp> to_prepare; /// the most important last
    std::unordered_set<std::string> not_preparable;
    bool may_prepare = false;
    bool is_preparing = false;
    std::vector<Rendered> rendered;
    std::vector<ThumbnailId> running;
    int rendering = 0;
    int reading_facts = 0;
    std::atomic<int> notes = 0;
    std::vector<ThumbnailResult> results;
    std::vector<FactsResult> facts;

    std::optional<ThumbnailJob> nextThumbnail()
    {
        const auto next = std::ranges::find_if(waiting.rbegin(), waiting.rend(), [this](const ThumbnailJob & job) {
            return !job.look || rendering < MOST_RENDERING;
        });
        if (next == waiting.rend())
            return std::nullopt;
        ThumbnailJob job = std::move(*next);
        waiting.erase(std::next(next).base());
        running.push_back(job.id);
        if (job.look)
            ++rendering;
        return job;
    }

    void finish(const ThumbnailJob & job, model::Result<Thumbnail> thumbnail, bool has_no_preview = false)
    {
        {
            const std::lock_guard lock(mutex);
            std::erase_if(running, [&](const ThumbnailId & id) { return id == job.id; });
            if (job.look)
                --rendering;
            results.push_back({job.id, std::move(thumbnail), has_no_preview});
        }
        changed.notify_all();
        on_ready();
    }

    std::optional<Thumbnail> findInCache(const std::string & key) const
    {
        const auto jpeg = services.cache->findThumbnail(key);
        if (!jpeg)
            return std::nullopt;
        auto image = services.decode(*jpeg);
        if (!image)
            return std::nullopt;
        return withHalf(std::move(*image));
    }

    model::Result<Thumbnail> keep(const std::string & key, model::Image image) const
    {
        image = core::reduced(std::move(image), SIZE);
        if (const auto jpeg = services.writer->encodeJpeg(image, {.quality = JPEG_QUALITY}))
            services.cache->storeThumbnail(key, *jpeg);
        return withHalf(std::move(image));
    }

    std::string keyOf(const ThumbnailJob & job) const
    {
        return job.look ? catalog::thumbnailKey(job.file, job.look->text, services.image_version) : catalog::thumbnailKey(job.file);
    }

    void load(const ThumbnailJob & job, const std::shared_ptr<State> & self)
    {
        const std::string key = keyOf(job);
        if (auto thumbnail = findInCache(key))
            return finish(job, std::move(*thumbnail));
        if (job.only_cached)
            return finish(job, std::unexpected(model::Error{model::ErrorCode::NotFound, "not in the cache"}));
        if (job.look)
            return services.renderer->render(job.look->request, [self, job](model::Result<model::RenderResult> result) {
                if (!result)
                    return self->finish(job, std::unexpected(result.error()));
                {
                    const std::lock_guard lock(self->mutex);
                    self->rendered.push_back({job, std::move(result->image)});
                }
                self->changed.notify_all();
            });

        bool has_no_preview = false;
        auto thumbnail = readStored(job.file, key, has_no_preview);
        if (!thumbnail && ++notes <= MOST_NOTES)
            logging::warning("{} has no thumbnail: {}", logging::quoted(job.file.path), thumbnail.error().message);
        finish(job, std::move(thumbnail), has_no_preview);
    }

    model::Result<Thumbnail> readStored(const catalog::FileStamp & file, const std::string & key, bool & has_no_preview) const
    {
        return withoutExceptions([&]() -> model::Result<Thumbnail> {
            const auto info = services.source->readInfo({file.path});
            if (!info)
                return std::unexpected(info.error());
            auto preview = services.source->readPreview({file.path}, SIZE);
            if (!preview)
            {
                has_no_preview = !model::isJpegName(file.path);
                return std::unexpected(preview.error());
            }
            model::Image image = core::upright(core::reduced(std::move(*preview), SIZE), info->orientation);
            if (info->preview_colours == model::PreviewColours::AdobeRgb)
                image = core::srgbFromAdobe(std::move(image));
            return keep(key, std::move(image));
        });
    }

    bool canPrepare() const
    {
        return may_prepare && !is_preparing && !to_prepare.empty() && waiting.empty() && running.empty() && reading_facts == 0;
    }

    void prepare(const catalog::FileStamp & file)
    {
        const std::string key = catalog::thumbnailKey(file);
        bool has_no_preview = false;
        bool is_read = true;
        bool is_kept = true;
        if (!not_preparable.contains(key) && !services.cache->hasThumbnail(key))
        {
            is_read = readStored(file, key, has_no_preview).has_value();
            is_kept = !is_read || services.cache->hasThumbnail(key);
        }
        const std::lock_guard lock(mutex);
        is_preparing = false;
        if (!is_read)
            not_preparable.insert(key);
        if (!is_kept) // the cache does not work, so all of it would be in vain
            to_prepare.clear();
    }

    void readFacts(const FactsJob & job)
    {
        std::optional<core::PhotoDetails> details;
        if (const auto info = withoutExceptions([&] { return services.source->readInfo({job.file.path}); }))
        {
            details = core::detailsOf(info->metadata);
            if (services.catalogue)
                services.catalogue->storeDetails(job.file, *details);
        }
        bool is_first = false;
        {
            const std::lock_guard lock(mutex);
            --reading_facts;
            is_first = facts.empty();
            facts.push_back({job.list, job.photo, std::move(details)});
        }
        if (is_first)
            on_ready();
    }

    void run(const std::shared_ptr<State> & self)
    {
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        std::unique_lock lock(mutex);
        while (!stop)
        {
            if (!rendered.empty())
            {
                Rendered next = std::move(rendered.back());
                rendered.pop_back();
                lock.unlock();
                finish(next.job, withoutExceptions([&] {
                    return keep(keyOf(next.job), std::move(next.image));
                }));
            }
            else if (const auto job = nextThumbnail())
            {
                lock.unlock();
                load(*job, self);
            }
            else if (!waiting_facts.empty())
            {
                const FactsJob next = std::move(waiting_facts.front());
                waiting_facts.pop_front();
                ++reading_facts;
                lock.unlock();
                readFacts(next);
            }
            else if (canPrepare())
            {
                const catalog::FileStamp next = std::move(to_prepare.back());
                to_prepare.pop_back();
                is_preparing = true;
                lock.unlock();
                prepare(next);
            }
            else
            {
                changed.wait(lock);
                continue;
            }
            lock.lock();
        }
    }
};

ThumbnailLoader::ThumbnailLoader(ThumbnailServices services, std::function<void()> on_ready) :
    m_state(std::make_shared<State>())
{
    m_state->services = std::move(services);
    m_state->on_ready = std::move(on_ready);
    const unsigned count = std::clamp(std::thread::hardware_concurrency() / 2, 2u, 6u);
    for (unsigned i = 0; i < count; ++i)
        m_threads.emplace_back([state = m_state] { state->run(state); });
}

ThumbnailLoader::~ThumbnailLoader()
{
    {
        const std::lock_guard lock(m_state->mutex);
        m_state->stop = true;
    }
    m_state->changed.notify_all();
    m_threads.clear();
    // the renderer can still have the state, and must not keep itself alive through it
    m_state->services = {};
}

void ThumbnailLoader::want(std::vector<ThumbnailJob> jobs)
{
    {
        const std::lock_guard lock(m_state->mutex);
        std::erase_if(jobs, [this](const ThumbnailJob & job) {
            return std::ranges::any_of(m_state->running, [&](const ThumbnailId & id) { return id == job.id; }) ||
                std::ranges::contains(m_state->results, job.id, &ThumbnailResult::id);
        });
        std::ranges::reverse(jobs);
        m_state->waiting = std::move(jobs);
    }
    m_state->changed.notify_all();
}

void ThumbnailLoader::prepare(std::vector<catalog::FileStamp> files)
{
    std::ranges::reverse(files);
    const std::lock_guard lock(m_state->mutex);
    m_state->to_prepare = std::move(files);
}

void ThumbnailLoader::allowPreparing(bool is_allowed)
{
    {
        const std::lock_guard lock(m_state->mutex);
        m_state->may_prepare = is_allowed;
        if (!m_state->canPrepare())
            return;
    }
    m_state->changed.notify_one();
}

bool ThumbnailLoader::isPrepared() const
{
    const std::lock_guard lock(m_state->mutex);
    return m_state->to_prepare.empty() && !m_state->is_preparing;
}

void ThumbnailLoader::readFacts(std::vector<FactsJob> jobs)
{
    {
        const std::lock_guard lock(m_state->mutex);
        std::ranges::move(jobs, std::back_inserter(m_state->waiting_facts));
    }
    m_state->changed.notify_all();
}

void ThumbnailLoader::forgetAll()
{
    const std::lock_guard lock(m_state->mutex);
    m_state->waiting.clear();
    m_state->waiting_facts.clear();
    m_state->to_prepare.clear();
    m_state->results.clear();
    m_state->facts.clear();
}

std::vector<ThumbnailResult> ThumbnailLoader::take(size_t limit)
{
    const std::lock_guard lock(m_state->mutex);
    const auto end = m_state->results.begin() + std::ptrdiff_t(std::min(limit, m_state->results.size()));
    std::vector<ThumbnailResult> taken(std::make_move_iterator(m_state->results.begin()), std::make_move_iterator(end));
    m_state->results.erase(m_state->results.begin(), end);
    return taken;
}

std::vector<FactsResult> ThumbnailLoader::takeFacts()
{
    const std::lock_guard lock(m_state->mutex);
    return std::exchange(m_state->facts, {});
}

bool ThumbnailLoader::hasThumbnails() const
{
    const std::lock_guard lock(m_state->mutex);
    return !m_state->results.empty();
}

bool ThumbnailLoader::hasFacts() const
{
    const std::lock_guard lock(m_state->mutex);
    return !m_state->facts.empty();
}

bool ThumbnailLoader::isIdle() const
{
    const std::lock_guard lock(m_state->mutex);
    return m_state->waiting.empty() && m_state->running.empty() && m_state->results.empty() &&
        m_state->waiting_facts.empty() && m_state->reading_facts == 0 && m_state->facts.empty();
}
}
