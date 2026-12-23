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
    m_jobs->findStep(*this)->writing = true;
    return true;
}

void JobStep::finish(model::Result<JobResult> result)
{
    Jobs::Running * running = m_jobs->findStep(*this);
    if (!running)
        return;
    running->job.items[m_index].result = std::move(result);
    running->writing = false;
    m_jobs->m_on_change(m_job);
    if (running->job.isFinished())
    {
        running->work = nullptr;
        return;
    }
    ++running->current;
    m_jobs->runCurrent(*running);
}

Jobs::Jobs(std::function<void(uint64_t)> on_change) :
    m_on_change(std::move(on_change))
{
}

uint64_t Jobs::start(JobKind kind, std::vector<model::PhotoId> photos, JobWork work)
{
    forgetOldJobs();
    const uint64_t number = m_next_number++;
    Running & running = m_jobs[number];
    running.job.number = number;
    running.job.kind = kind;
    for (model::PhotoId & photo : photos)
        running.job.items.push_back({std::move(photo)});
    running.work = std::move(work);
    m_on_change(number);
    if (m_closed)
        cancel(running);
    else if (!running.job.items.empty())
        runCurrent(running);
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

/// Null when the result of the step is not expected any more.
Jobs::Running * Jobs::findStep(const JobStep & step)
{
    const auto it = m_jobs.find(step.m_job);
    if (it == m_jobs.end() || it->second.job.items[step.m_index].result)
        return nullptr;
    return &it->second;
}

void Jobs::runCurrent(Running & running)
{
    const JobWork work = running.work;
    work(JobStep(*this, running.job.number, running.current, running.job.items[running.current].photo));
}

void Jobs::cancel(Running & running)
{
    if (running.job.isFinished() || running.job.cancelled)
        return;
    running.job.cancelled = true;
    for (size_t i = 0; i < running.job.items.size(); ++i)
    {
        JobItem & item = running.job.items[i];
        if (!item.result && !(running.writing && i == running.current))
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
