#include "scheduler.h"

#include <algorithm>
#include <chrono>
#include <new>
#include <utility>
#include <CVLight/light_base.h>
#include "checks.h"
#include "probe_area.h"
#include "render/lens_measurement.h"
#include "source_search.h"

namespace render
{
namespace
{
const int MAX_FAILURES = 2;
const std::chrono::milliseconds MEMORY_COMES_BACK{150}; /// 1.2 GB needed 80 ms on a tablet

model::Error notEnoughMemory()
{
    return {model::ErrorCode::OutOfMemory, "not enough memory"};
}

size_t bytesOnGpu(const model::SensorInfo & sensor, bool has_two_details = false)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    const size_t pixels = size_t(area.w) * area.h;
    const size_t halves = pixels * 8 / 3; // all of them together, with 16 bits; most requests need only the first ones
    const size_t linear = pixels * (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR ? 8 : 2);
    const size_t cell = size_t(cvl::LightBase::cellSize({area.w, area.h}));
    const size_t light_base = pixels / (cell * cell) * 32;
    return (pixels * 8 + halves + light_base) * (has_two_details ? 2 : 1) + linear;
}

/// With the copy of the samples. A whole picture in full size needs no smaller versions.
uint64_t bytesForLoading(const model::SensorInfo & sensor, size_t samples, model::Priority priority)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    return bytesOnGpu(sensor) + samples - (priority == model::Priority::Export ? size_t(area.w) * area.h * 8 / 3 : 0);
}

bool isThumbnail(const model::RenderRequest & request)
{
    return request.priority == model::Priority::VisibleThumbnail;
}
}

Scheduler::Scheduler(std::shared_ptr<model::PhotoSource> source, CreateGpu create_gpu, size_t photo_memory,
    std::shared_ptr<Display> display, MemoryRules memory) :
    m_source(std::move(source)), m_create_gpu(std::move(create_gpu)), m_photo_memory(photo_memory),
    m_display(std::move(display)), m_memory(std::move(memory))
{
    m_reader_for_all = std::jthread([this] { runReader(false); });
    m_reader_for_visible = std::jthread([this] { runReader(true); });
    m_render_thread = std::jthread([this] { runRenderThread(); });
}

Scheduler::~Scheduler()
{
    {
        const Lock lock(m_mutex);
        m_stop = true;
    }
    m_render_work.notify_all();
    m_read_work.notify_all();
    m_render_thread.join();
}

void Scheduler::render(model::RenderRequest request, RenderDone done)
{
    const auto checked = checkRequest(request);
    auto job = std::make_shared<Job>(request.photo, request.priority, request.view);
    job->work = RenderWork{std::move(request), std::move(done)};
    {
        const Lock lock(m_mutex);
        if (!checked)
            finish(job, checked.error());
        else
        {
            if (job->priority == model::Priority::VisiblePreview)
                m_visible_photo = job->photo;
            auto place = m_jobs.end();
            if (job->view)
                place = std::ranges::find_if(m_jobs, [&](const JobPtr & old) { return old->view == job->view && !old->started; });
            const JobPtr replaced = place == m_jobs.end() ? nullptr : *place;
            if (replaced && replaced->priority == job->priority)
                *place = job;
            else
                m_jobs.insert(std::ranges::upper_bound(m_jobs, job->priority, {}, &Job::priority), job);
            if (replaced)
                finish(replaced, {model::ErrorCode::Replaced, "a newer request for the same view took its place"});
        }
    }
    m_render_work.notify_all();
    m_read_work.notify_all();
}

void Scheduler::probe(const model::PhotoId & photo, model::Point sensor_point, float radius, ProbeDone done)
{
    const auto checked = checkProbe(sensor_point, radius);
    auto job = std::make_shared<Job>(photo, model::Priority::VisiblePreview);
    job->work = ProbeWork{sensor_point, radius, std::move(done)};
    {
        const Lock lock(m_mutex);
        if (!checked)
            finish(job, checked.error());
        else
            m_jobs.insert(std::ranges::upper_bound(m_jobs, job->priority, {}, &Job::priority), job);
    }
    m_render_work.notify_all();
    m_read_work.notify_all();
}

void Scheduler::chooseSources(const model::PhotoId & photo, model::Spots spots, std::vector<size_t> chosen,
    model::Priority priority, SpotsDone done)
{
    auto checked = checkSpots(spots);
    if (checked && std::ranges::any_of(chosen, [&](size_t index) { return index >= spots.size(); }))
        checked = std::unexpected(model::Error{model::ErrorCode::InvalidValue, "there is no such spot"});
    auto job = std::make_shared<Job>(photo, priority);
    job->work = SourceWork{std::move(spots), std::move(chosen), std::move(done)};
    {
        const Lock lock(m_mutex);
        if (!checked)
            finish(job, checked.error());
        else
            m_jobs.insert(std::ranges::upper_bound(m_jobs, job->priority, {}, &Job::priority), job);
    }
    m_render_work.notify_all();
    m_read_work.notify_all();
}

void Scheduler::forget(const model::PhotoId & photo)
{
    {
        const Lock lock(m_mutex);
        const std::vector<JobPtr> jobs = m_jobs;
        for (const JobPtr & job : jobs)
            if (job->photo == photo && !job->started)
                finish(job, {model::ErrorCode::NotFound, "the photo was moved or removed"});
        if (const auto known = m_photos.find(photo); known != m_photos.end())
            known->second.outdated = true;
        if (m_visible_photo == photo)
            m_visible_photo.reset();
    }
    m_render_work.notify_all();
}

void Scheduler::releasePhotos()
{
    {
        const Lock lock(m_mutex);
        m_visible_photo.reset();
        m_releases_photos = true;
    }
    m_render_work.notify_all();
}

void Scheduler::releaseKeptDetail()
{
    {
        const Lock lock(m_mutex);
        m_drops_kept_detail = true;
    }
    m_render_work.notify_all();
}

void Scheduler::releaseOtherPhotos()
{
    {
        const Lock lock(m_mutex);
        m_releases_photos = true;
    }
    m_render_work.notify_all();
}

void Scheduler::pause(bool is_paused)
{
    {
        const Lock lock(m_mutex);
        m_is_paused = is_paused;
        m_releases_photos |= is_paused;
        m_others_wait_until = {};
        dropUnneededData();
    }
    m_render_work.notify_all();
    m_read_work.notify_all();
}

void Scheduler::compare(const model::PhotoId & photo, std::shared_ptr<const model::EditState> edited,
    std::shared_ptr<const model::EditState> before)
{
    {
        const Lock lock(m_mutex);
        const DetailSettings detail = detailSettings(edited->detail);
        m_comparison = Comparison{photo, detail, before ? detailSettings(before->detail) : detail};
    }
    m_render_work.notify_all();
}

bool Scheduler::hasLittleMemory() const
{
    return m_has_little_memory;
}

std::optional<DetailSettings> Scheduler::comparedDetail(const RenderWork & work, const Photo & photo) const
{
    if (!m_comparison || m_comparison->photo != work.request.photo || m_comparison->edited == m_comparison->before ||
        photo.too_large_for_detail || photo.is_memory_short)
        return std::nullopt;
    const bool is_before = detailSettings(work.request.state->detail) == m_comparison->before;
    return is_before ? m_comparison->edited : m_comparison->before;
}

bool Scheduler::hasUnneededDetail(const model::PhotoId & id, const Photo & photo) const
{
    return photo.state == PhotoState::OnGpu && photo.has_two_details &&
        (m_comparison->photo != id || m_comparison->edited == m_comparison->before);
}

void Scheduler::dropUnneededDetail(Lock & lock)
{
    for (auto & [id, photo] : m_photos)
        if (hasUnneededDetail(id, photo))
        {
            photo.has_two_details = false;
            photo.bytes = memoryOf(photo);
            const std::optional<DetailSettings> needed = m_comparison->photo == id ? std::optional(m_comparison->edited) : std::nullopt;
            lock.unlock();
            if (needed)
                m_gpu->chooseDetail(*photo.image, *needed, nullptr);
            m_gpu->dropOtherDetail(*photo.image);
            lock.lock();
            return;
        }
}

void Scheduler::runRenderThread()
{
    Lock lock(m_mutex);
    for (;;)
    {
        // while the first file is being read, there is time to create the context
        const auto canPrepare = [this] { return !m_gpu && !m_gpu_was_prepared && !m_jobs.empty(); };
        const auto hasWork = [&] {
            return m_stop || m_releases_photos || m_drops_kept_detail || !m_finished.empty() || nextJob() || canPrepare() ||
                std::ranges::any_of(m_photos, [this](const auto & entry) {
                    return canDrop(entry.first, entry.second) || hasUnneededDetail(entry.first, entry.second);
                });
        };
        if (m_others_wait_until > Clock::now())
            m_render_work.wait_until(lock, m_others_wait_until, hasWork);
        else
            m_render_work.wait(lock, hasWork);
        dropUnneededDetail(lock);
        dropOutdatedPhotos(lock);
        if (std::exchange(m_drops_kept_detail, false))
            dropKeptDetail(lock);
        if (std::exchange(m_releases_photos, false))
        {
            freeMemory(lock, m_photo_memory + 1);
            if (m_gpu && std::ranges::none_of(m_photos, [](const auto & entry) { return entry.second.state == PhotoState::OnGpu; }))
                m_gpu->dropBuffers();
        }
        if (m_stop)
        {
            while (!m_jobs.empty())
                finish(JobPtr(m_jobs.front()), {model::ErrorCode::Cancelled, "the renderer was closed"});
        }
        if (!m_finished.empty())
            deliver(lock);
        else if (m_stop)
            break;
        else if (const JobPtr job = nextJob())
        {
            Photo & photo = m_photos.at(job->photo);
            if (photo.state == PhotoState::Read)
                upload(lock, job, photo);
            else
                work(lock, job, photo);
        }
        else if (canPrepare())
        {
            m_gpu_was_prepared = true;
            lock.unlock();
            try
            {
                gpu();
            }
            catch (const std::exception &)
            {
                // the first step tries it again and reports the error
            }
            lock.lock();
        }
    }
    m_photos.clear();
    m_gpu.reset();
}

void Scheduler::deliver(Lock & lock)
{
    std::vector<std::function<void()>> finished = std::exchange(m_finished, {});
    lock.unlock();
    for (std::function<void()> & completion : finished)
    {
        completion();
        completion = nullptr;
    }
    lock.lock();
}

Scheduler::JobPtr Scheduler::nextJob() const
{
    JobPtr later;
    const bool others_wait = m_others_wait_until > Clock::now();
    for (const JobPtr & job : m_jobs)
    {
        if (isPaused(*job) || (others_wait && job->priority != model::Priority::VisiblePreview))
            continue;
        if (later && later->priority != job->priority)
            break;
        const auto photo = m_photos.find(job->photo);
        if (photo == m_photos.end() || photo->second.state == PhotoState::Reading || (!job->started && photo->second.outdated))
            continue;
        if (photo->second.state != PhotoState::OnGpu || !needsDetail(*job, photo->second))
            return job;
        if (!later)
            later = job;
    }
    return later;
}

bool Scheduler::needsDetail(const Job & job, const Photo & photo) const
{
    const RenderWork * work = std::get_if<RenderWork>(&job.work);
    if (!work)
        return false;
    if (canBeUnfinished(*work, photo))
        return !m_gpu->hasHighlights(*photo.image, possibleDetail(*work, photo).highlights);
    return !m_gpu->hasDetail(*photo.image, possibleDetail(*work, photo));
}

/// A preview waits when only the sharpening is missing, because that is one short step.
bool Scheduler::canBeUnfinished(const RenderWork & work, const Photo & photo) const
{
    return isThumbnail(work.request) || (work.request.may_be_unfinished && !m_gpu->canSharpen(*photo.image, possibleDetail(work, photo)));
}

size_t Scheduler::memoryOf(const Photo & photo) const
{
    return bytesOnGpu(photo.info.sensor, photo.has_two_details) + m_gpu->keptBytes(*photo.image);
}

DetailSettings Scheduler::possibleDetail(const RenderWork & work, const Photo & photo)
{
    const DetailSettings settings = detailSettings(work.request.state->detail);
    return skipsDetail(work, photo) ? settings.withoutDetail() : settings;
}

bool Scheduler::skipsDetail(const RenderWork & work, const Photo & photo)
{
    return photo.too_large_for_detail || (photo.is_memory_short && work.request.priority != model::Priority::Export);
}

bool Scheduler::isNeeded(const model::PhotoId & photo) const
{
    return std::ranges::any_of(m_jobs, [&](const JobPtr & job) { return job->photo == photo && !isPaused(*job); });
}

bool Scheduler::isPaused(const Job & job) const
{
    return m_is_paused && job.priority != model::Priority::Export;
}

uint64_t Scheduler::bytesForStep(const Job & job, const Photo & photo, bool only_detail, const DetailSettings * other) const
{
    const RenderWork * work = std::get_if<RenderWork>(&job.work);
    if (!work)
        return 0;
    if (only_detail)
    {
        const DetailSettings wanted = possibleDetail(*work, photo);
        return m_gpu->bytesForDetail(*photo.image, canBeUnfinished(*work, photo) ? wanted.withoutDetail() : wanted, other);
    }
    const model::Size size = work->request.output_size;
    return job.priority == model::Priority::Export && work->next_row == 0 ?
        uint64_t(size.width) * size.height * pixelSize(work->request.format) : 0;
}

Scheduler::Room Scheduler::makeRoom(Lock & lock, const Job & job, const Photo & photo, const std::function<uint64_t()> & needed)
{
    const auto isEnough = [&] {
        const uint64_t bytes = needed();
        return bytes == 0 || m_memory.spare() >= bytes;
    };
    if (!m_memory.spare || isEnough())
        return Room::Enough;
    dropKeptDetail(lock);
    bool may_come_later = true;
    while (!isEnough())
    {
        auto next = m_photos.end();
        for (auto it = m_photos.begin(); it != m_photos.end(); ++it)
        {
            if (it->second.state != PhotoState::OnGpu || it->second.outdated || &it->second == &photo)
                continue;
            const auto order = [&](const auto & entry) { return std::pair(entry.first == m_visible_photo, entry.second.last_used); };
            if (next == m_photos.end() || order(*it) < order(*next))
                next = it;
        }
        if (next == m_photos.end())
        {
            if (!std::exchange(may_come_later, false))
                return Room::Short;
            lock.unlock();
            std::this_thread::sleep_for(MEMORY_COMES_BACK);
            lock.lock();
            continue;
        }
        const Clock::time_point pause_end = m_visible_used + m_memory.pause_of_others;
        if (next->first == m_visible_photo && job.priority != model::Priority::VisiblePreview && pause_end > Clock::now())
        {
            m_others_wait_until = pause_end;
            return Room::Later;
        }
        std::unique_ptr<GpuPhoto> given_up = std::move(next->second.image);
        m_photos.erase(next);
        lock.unlock();
        given_up.reset();
        lock.lock();
        m_read_work.notify_all();
    }
    return Room::Enough;
}

void Scheduler::dropKeptDetail(Lock & lock)
{
    for (auto & [id, photo] : m_photos)
    {
        if (photo.state != PhotoState::OnGpu)
            continue;
        lock.unlock();
        m_gpu->dropKeptDetail(*photo.image);
        lock.lock();
        photo.has_two_details = false;
        photo.bytes = memoryOf(photo);
    }
}

bool Scheduler::isWaiting(const JobPtr & job) const
{
    return std::ranges::contains(m_jobs, job);
}

void Scheduler::upload(Lock & lock, const JobPtr & job, Photo & photo)
{
    const RenderWork * request = std::get_if<RenderWork>(&job->work);
    const bool with_highlights = !request || request->request.state->detail.highlights;
    photo.state = PhotoState::Uploading;
    const uint64_t needed = bytesForLoading(photo.data.info.sensor, photo.data.samples.size(), job->priority);
    const Room room = makeRoom(lock, *job, photo, [&] { return needed; });
    if (room == Room::Later || (room == Room::Short && job->priority == model::Priority::Export))
    {
        photo.state = PhotoState::Read;
        if (room == Room::Short && isWaiting(job))
            finish(job, notEnoughMemory());
        return dropUnneededData();
    }
    SensorData data = std::move(photo.data);
    photo.data = {};
    m_read_work.notify_all();
    const size_t bytes = bytesOnGpu(data.info.sensor);
    freeMemory(lock, bytes);
    lock.unlock();

    std::unique_ptr<GpuPhoto> image;
    std::optional<model::Error> error;
    std::string failure;
    try
    {
        const model::Size limit = gpu().maxImageSize();
        if (data.info.sensor.size.width > limit.width || data.info.sensor.size.height > limit.height)
            error = {model::ErrorCode::Unsupported, "the photo is too large for the graphics device"};
        else
            image = gpu().load(data.info, data.samples, with_highlights);
    }
    catch (const std::bad_alloc &)
    {
        error = notEnoughMemory();
    }
    catch (const std::exception & e)
    {
        failure = e.what();
    }
    data.samples = {};

    lock.lock();
    if (image)
    {
        photo.image = std::move(image);
        photo.info = std::move(data.info);
        photo.bytes = bytes;
        photo.last_used = ++m_uses;
        photo.state = PhotoState::OnGpu;
    }
    else if (error)
    {
        m_photos.erase(job->photo);
        finishAll(job->photo, *error);
    }
    else
        failed(lock, job, failure);
}

void Scheduler::work(Lock & lock, const JobPtr & job, Photo & photo)
{
    const bool only_detail = needsDetail(*job, photo);
    const bool is_export = job->priority == model::Priority::Export;
    const RenderWork * asked = std::get_if<RenderWork>(&job->work);
    const std::optional<DetailSettings> compared = asked ? comparedDetail(*asked, photo) : std::nullopt;
    const DetailSettings * other = compared ? &*compared : nullptr;
    const Room room = makeRoom(lock, *job, photo, [&] { return bytesForStep(*job, photo, only_detail, other); });
    if (room == Room::Later || !isWaiting(job)) // it can be replaced while other photos are given up
        return;
    if (room == Room::Short && is_export)
        return finish(job, notEnoughMemory());
    if (room == Room::Short)
    {
        photo.is_memory_short = true;
        return;
    }
    if (!only_detail)
        job->started = true;
    photo.last_used = ++m_uses;
    lock.unlock();

    std::optional<model::Error> error;
    std::string failure;
    std::optional<Eigen::Vector3f> colour;
    try
    {
        if (RenderWork * work = std::get_if<RenderWork>(&job->work))
        {
            if (only_detail)
            {
                const DetailSettings wanted = possibleDetail(*work, photo);
                const bool has_room = gpu().improveDetail(*photo.image,
                    canBeUnfinished(*work, photo) ? wanted.withoutDetail() : wanted, other);
                if (!has_room && is_export && m_memory.spare)
                    error = notEnoughMemory();
                else
                    photo.too_large_for_detail |= !has_room;
                photo.is_memory_short &= !has_room || !is_export;
            }
            else if (work->request.output_size.width > gpu().maxImageSize().width)
                error = {model::ErrorCode::InvalidValue, "the image is too wide for the graphics device"};
            else
            {
                gpu().chooseDetail(*photo.image, possibleDetail(*work, photo), other);
                error = renderStrip(*work, photo);
            }
        }
        else if (SourceWork * search = std::get_if<SourceWork>(&job->work))
        {
            const color::Rect2i & area = photo.info.sensor.linearization.active_area;
            if (search->next < search->chosen.size())
            {
                const size_t index = search->chosen[search->next++];
                search->spots[index].source = findSource(search->spots, index, {area.w, area.h}, photo.info.sensor.mosaic,
                    [&](const PixelRect & part) { return gpu().readSensor(*photo.image, part); });
            }
        }
        else
        {
            const ProbeWork & probe = std::get<ProbeWork>(job->work);
            const color::Rect2i & area = photo.info.sensor.linearization.active_area;
            colour = averageColour(gpu(), *photo.image, {area.w, area.h}, probe.point, probe.radius);
            if (photo.info.gains)
                colour->array() *= photo.info.gains->at({probe.point.x, probe.point.y});
        }
    }
    catch (const std::bad_alloc &)
    {
        error = notEnoughMemory();
    }
    catch (const std::exception & e)
    {
        failure = e.what();
        if (failure.empty())
            failure = "unknown error";
    }

    lock.lock();
    if (job->priority == model::Priority::VisiblePreview)
        m_visible_used = Clock::now();
    if (error)
    {
        if (isWaiting(job))
            finish(job, *error);
    }
    else if (!failure.empty())
        return failed(lock, job, failure);
    else if (only_detail)
    {
        photo.has_two_details = gpu().hasTwoDetails(*photo.image);
        photo.bytes = memoryOf(photo);
        freeMemory(lock, 0);
        return;
    }
    else if (RenderWork * work = std::get_if<RenderWork>(&job->work))
    {
        if (work->next_row < work->request.output_size.height)
            return;
        m_finished.push_back([done = std::move(work->done), result = std::move(work->result)]() mutable { done(std::move(result)); });
        finish(job);
    }
    else if (SourceWork * search = std::get_if<SourceWork>(&job->work))
    {
        if (search->next < search->chosen.size())
            return;
        m_finished.push_back([done = std::move(search->done), spots = std::move(search->spots)]() mutable { done(std::move(spots)); });
        finish(job);
    }
    else
    {
        m_finished.push_back([done = std::move(std::get<ProbeWork>(job->work).done), colour] { done(*colour); });
        finish(job);
    }
    freeMemory(lock, 0);
}

std::optional<model::Error> Scheduler::renderStrip(RenderWork & work, const Photo & photo)
{
    model::Image & image = work.result.image;
    if (!work.setup)
    {
        const RenderSetup setup = prepareRender(work.request, photo.info);
        image.size = setup.output_size;
        image.format = setup.format;
        if (m_display && work.request.for_window && image.format == model::OutputFormat::Rgba8)
        {
            work.window_image = m_display->take(image.size);
            if (!work.window_image)
                return model::Error{model::ErrorCode::Cancelled, "the window was closed"};
            work.result.display_image = work.window_image;
        }
        else
            image.pixels.resize(size_t(image.size.width) * image.size.height * pixelSize(image.format));
        if (work.request.priority == model::Priority::VisiblePreview || work.request.for_window)
            work.result.statistics.emplace();
        work.setup = setup;
        if (setup.fringes)
            work.result.fringes_corrected = photo.info.lens.fringes_source;
    }
    const size_t row_bytes = image.size.width * pixelSize(image.format);
    const Strip strip = m_strips.next(image.size, work.next_row,
        work.request.priority == model::Priority::VisiblePreview);

    if (work.request.may_be_unfinished && !gpu().hasDetail(*photo.image, possibleDetail(work, photo)))
        work.result.finished = false;
    work.result.detail_skipped |= skipsDetail(work, photo) && !detailSettings(work.request.state->detail).isOff() &&
        !isThumbnail(work.request);

    StripStatistics part;
    StripStatistics * statistics = work.result.statistics ? &part : nullptr;
    const auto start = std::chrono::steady_clock::now();
    if (work.window_image)
        gpu().render(*photo.image, *work.setup, strip, *work.window_image, statistics);
    else
        gpu().render(*photo.image, *work.setup, strip,
            std::span(image.pixels).subspan(strip.first_row * row_bytes, strip.rows * row_bytes), statistics);
    m_strips.measured(image.size, strip, std::chrono::steady_clock::now() - start);

    work.next_row += strip.rows;
    if (work.result.statistics)
    {
        for (size_t channel = 0; channel < part.histogram.size(); ++channel)
            for (size_t bin = 0; bin < part.histogram[channel].size(); ++bin)
                work.result.statistics->histogram[channel][bin] += part.histogram[channel][bin];
        work.clipped += part.clipped;
        work.result.statistics->clipped_share =
            float(double(work.clipped) / (double(image.size.width) * image.size.height));
    }
    return std::nullopt;
}

/// Photos that a request needs and the visible photo stay.
void Scheduler::freeMemory(Lock & lock, size_t needed)
{
    std::vector<std::unique_ptr<GpuPhoto>> unused;
    for (;;)
    {
        size_t total = needed;
        auto oldest = m_photos.end();
        for (auto it = m_photos.begin(); it != m_photos.end(); ++it)
        {
            if (it->second.state != PhotoState::OnGpu)
                continue;
            total += it->second.bytes;
            if ((it->first != m_visible_photo || m_is_paused) && !isNeeded(it->first) &&
                (oldest == m_photos.end() || it->second.last_used < oldest->second.last_used))
                oldest = it;
        }
        if (total <= m_photo_memory || oldest == m_photos.end())
            break;
        unused.push_back(std::move(oldest->second.image));
        m_photos.erase(oldest);
    }
    if (unused.empty())
        return;
    lock.unlock();
    unused.clear();
    lock.lock();
}

Gpu & Scheduler::gpu()
{
    if (!m_gpu)
    {
        m_gpu = m_create_gpu();
        m_has_little_memory = m_gpu->hasLittleMemory();
    }
    return *m_gpu;
}

void Scheduler::failed(Lock & lock, const JobPtr & job, const std::string & message)
{
    std::vector<model::PhotoId> outdated;
    for (const auto & [id, photo] : m_photos)
        if (photo.outdated)
            outdated.push_back(id);
    for (const model::PhotoId & id : outdated)
        finishAll(id, {model::ErrorCode::GpuFailure, "the graphics device reported an error: " + message});
    std::vector<std::unique_ptr<GpuPhoto>> lost;
    std::erase_if(m_photos, [&](auto & entry) {
        Photo & photo = entry.second;
        if (photo.state != PhotoState::Uploading && photo.state != PhotoState::OnGpu)
            return false;
        lost.push_back(std::move(photo.image));
        return true;
    });
    for (const JobPtr & other : m_jobs)
    {
        other->started = false;
        if (SourceWork * search = std::get_if<SourceWork>(&other->work))
            search->next = 0;
    }
    if (isWaiting(job) && ++job->failures >= MAX_FAILURES)
        finish(job, {model::ErrorCode::GpuFailure, "the graphics device reported an error: " + message});
    lock.unlock();
    lost.clear();
    m_gpu.reset();
    lock.lock();
    m_read_work.notify_all();
}

void Scheduler::finish(const JobPtr & job)
{
    std::erase(m_jobs, job);
    dropUnneededData();
}

void Scheduler::finish(const JobPtr & job, model::Error error)
{
    std::visit([&](auto & work) {
        m_finished.push_back([done = std::move(work.done), error = std::move(error)] { done(std::unexpected(error)); });
    }, job->work);
    finish(job);
}

void Scheduler::finishAll(const model::PhotoId & photo, const model::Error & error)
{
    const std::vector<JobPtr> jobs = m_jobs;
    for (const JobPtr & job : jobs)
    {
        if (job->photo == photo)
            finish(job, error);
    }
}

void Scheduler::dropUnneededData()
{
    if (std::erase_if(m_photos, [this](const auto & entry) {
            return entry.second.state == PhotoState::Read && !isNeeded(entry.first);
        }) > 0)
        m_read_work.notify_all();
}

bool Scheduler::canDrop(const model::PhotoId & id, const Photo & photo) const
{
    return photo.outdated && photo.state != PhotoState::Reading &&
        std::ranges::none_of(m_jobs, [&](const JobPtr & job) { return job->started && job->photo == id; });
}

void Scheduler::dropOutdatedPhotos(Lock & lock)
{
    std::vector<std::unique_ptr<GpuPhoto>> images;
    const size_t count = std::erase_if(m_photos, [&](auto & entry) {
        if (!canDrop(entry.first, entry.second))
            return false;
        images.push_back(std::move(entry.second.image));
        return true;
    });
    if (count == 0)
        return;
    lock.unlock();
    images.clear();
    lock.lock();
    m_read_work.notify_all();
}

void Scheduler::runReader(bool only_visible)
{
    std::optional<model::PhotoId> last;
    Lock lock(m_mutex);
    for (;;)
    {
        JobPtr job;
        m_read_work.wait(lock, [&] { return m_stop || (job = nextToRead(only_visible, last)); });
        if (m_stop)
            return;
        const model::PhotoId id = job->photo;
        job = nullptr;
        last = id;
        m_photos[id].state = PhotoState::Reading;
        lock.unlock();
        auto data = readPhoto(id);
        lock.lock();
        if (m_stop)
            return;
        if (data)
        {
            Photo & photo = m_photos.at(id);
            photo.data = std::move(*data);
            photo.state = PhotoState::Read;
            dropUnneededData();
        }
        else
        {
            m_photos.erase(id);
            finishAll(id, data.error());
        }
        m_render_work.notify_all();
    }
}

Scheduler::JobPtr Scheduler::nextToRead(bool only_visible, const std::optional<model::PhotoId> & last) const
{
    if (last)
    {
        const auto photo = m_photos.find(*last);
        if (photo != m_photos.end() && photo->second.state == PhotoState::Read)
            return nullptr;
    }
    const auto job = std::ranges::find_if(m_jobs, [this](const JobPtr & job) {
        return !m_photos.contains(job->photo) && !isPaused(*job);
    });
    if (job == m_jobs.end() || (only_visible && (*job)->priority != model::Priority::VisiblePreview))
        return nullptr;
    return *job;
}

model::Result<Scheduler::SensorData> Scheduler::readPhoto(const model::PhotoId & photo)
{
    try
    {
        auto info = m_source->readInfo(photo);
        if (!info)
            return std::unexpected(info.error());
        if (const auto checked = checkSensor(info->sensor); !checked)
            return std::unexpected(checked.error());
        auto samples = m_source->readSensorData(photo);
        if (!samples)
            return std::unexpected(samples.error());
        if (samples->size() != sampleBytes(info->sensor))
            return std::unexpected(model::Error{model::ErrorCode::Corrupt, "the sensor data has the wrong size"});
        measureLens(*info, *samples);
        return SensorData{std::move(*info), std::move(*samples)};
    }
    catch (const std::bad_alloc &)
    {
        return std::unexpected(notEnoughMemory());
    }
    catch (const std::exception & e)
    {
        return std::unexpected(model::Error{model::ErrorCode::Corrupt, e.what()});
    }
}
}
