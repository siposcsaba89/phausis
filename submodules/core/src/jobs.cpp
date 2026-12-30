#include "core/jobs.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

namespace core
{
size_t Job::finishedItems() const
{
    return std::ranges::count_if(items, [](const JobItem & item) { return item.result.has_value(); });
}

bool Job::isFinished() const
{
    return finishedItems() == items.size();
}

float Job::progress() const
{
    float done = 0.0f;
    for (const JobItem & item : items)
        done += item.result ? 1.0f : item.progress;
    return items.empty() ? 1.0f : done / float(items.size());
}

JobStep::JobStep(Jobs & jobs, uint64_t job, size_t index, model::PhotoId photo) :
    m_jobs(&jobs), m_job(job), m_index(index), m_photo(std::move(photo))
{
}

const model::PhotoId & JobStep::photo() const
{
    return m_photo;
}

bool JobStep::isWanted() const
{
    const Jobs::Running * running = m_jobs->findStep(*this);
    return running && !running->job.cancelled;
}

bool JobStep::startWriting()
{
    if (!isWanted())
        return false;
    m_jobs->findStep(*this)->writing.insert(m_index);
    return true;
}

std::shared_ptr<const std::atomic<bool>> JobStep::stopFlag() const
{
    const Jobs::Running * running = m_jobs->findStep(*this);
    return running ? running->stop : std::make_shared<std::atomic<bool>>(true);
}

void JobStep::report(float progress, JobStage stage)
{
    if (Jobs::Running * running = m_jobs->findStep(*this))
    {
        running->job.items[m_index].progress = progress;
        running->job.items[m_index].stage = stage;
        m_jobs->m_on_change(m_job);
    }
}

void JobStep::setAtOnce(size_t photos)
{
    if (Jobs::Running * running = m_jobs->findStep(*this))
        running->at_once = photos;
}

void JobStep::finish(model::Result<JobResult> result)
{
    Jobs::Running * running = m_jobs->findStep(*this);
    if (!running)
        return;
    running->job.items[m_index].result = std::move(result);
    running->writing.erase(m_index);
    --running->active;
    m_jobs->m_on_change(m_job);
    if (running->job.isFinished())
    {
        running->work = nullptr;
        return;
    }
    m_jobs->startNext(*running);
}

Jobs::Jobs(std::function<void(uint64_t)> on_change) :
    m_on_change(std::move(on_change))
{
}

uint64_t Jobs::start(JobKind kind, std::vector<model::PhotoId> photos, JobWork work, JobOptions options)
{
    forgetOldJobs();
    const uint64_t number = m_next_number++;
    Running & running = m_jobs[number];
    running.job.number = number;
    running.job.kind = kind;
    running.job.group = options.group;
    running.at_once = options.at_once;
    for (model::PhotoId & photo : photos)
        running.job.items.push_back({std::move(photo)});
    running.work = std::move(work);
    m_on_change(number);
    if (m_closed)
        cancel(running);
    else
        startNext(running);
    return number;
}

const Job * Jobs::find(uint64_t number) const
{
    const auto it = m_jobs.find(number);
    return it == m_jobs.end() ? nullptr : &it->second.job;
}

model::Result<void> Jobs::cancel(uint64_t number)
{
    const auto it = m_jobs.find(number);
    if (it == m_jobs.end())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, std::format("there is no job {}", number)});
    cancel(it->second);
    return {};
}

void Jobs::close()
{
    m_closed = true;
    for (Running & running : m_jobs | std::views::values)
        cancel(running);
}

bool Jobs::isIdle() const
{
    return std::ranges::all_of(m_jobs | std::views::values,
        [](const Running & running) { return running.job.isFinished(); });
}

bool Jobs::isRunning(GroupId group) const
{
    return std::ranges::any_of(m_jobs | std::views::values,
        [group](const Running & running) { return running.job.group == group && !running.job.isFinished(); });
}

bool Jobs::isRunning(JobKind kind) const
{
    return std::ranges::any_of(m_jobs | std::views::values,
        [kind](const Running & running) { return running.job.kind == kind && !running.job.isFinished(); });
}

bool Jobs::isWaiting(JobKind kind, const std::vector<model::PhotoId> & photos) const
{
    const auto waits = [&](const JobItem & item) { return !item.result && std::ranges::contains(photos, item.photo); };
    return std::ranges::any_of(m_jobs | std::views::values, [&](const Running & running) {
        return running.job.kind == kind && !running.job.isFinished() && std::ranges::any_of(running.job.items, waits);
    });
}

/// Null when the result of the step is not expected any more.
Jobs::Running * Jobs::findStep(const JobStep & step)
{
    const auto it = m_jobs.find(step.m_job);
    if (it == m_jobs.end() || it->second.job.items[step.m_index].result)
        return nullptr;
    return &it->second;
}

void Jobs::startNext(Running & running)
{
    const JobWork work = running.work;
    while (!running.job.cancelled && running.active < running.at_once && running.next < running.job.items.size())
    {
        const size_t index = running.next++;
        ++running.active;
        work(JobStep(*this, running.job.number, index, running.job.items[index].photo));
    }
}

void Jobs::cancel(Running & running)
{
    if (running.job.isFinished() || running.job.cancelled)
        return;
    running.job.cancelled = true;
    *running.stop = true;
    for (size_t i = 0; i < running.job.items.size(); ++i)
    {
        JobItem & item = running.job.items[i];
        if (!item.result && !running.writing.contains(i))
            item.result = std::unexpected(model::Error{model::ErrorCode::Cancelled, "the job was cancelled"});
    }
    m_on_change(running.job.number);
}

void Jobs::forgetOldJobs()
{
    size_t finished = std::ranges::count_if(m_jobs | std::views::values,
        [](const Running & running) { return running.job.isFinished(); });
    for (auto it = m_jobs.begin(); it != m_jobs.end() && finished > MAX_FINISHED;)
    {
        const bool forget = it->second.job.isFinished();
        it = forget ? m_jobs.erase(it) : std::next(it);
        finished -= forget;
    }
}
}
