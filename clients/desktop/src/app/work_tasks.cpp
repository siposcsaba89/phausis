#include <app/work_tasks.h>

#include <chrono>
#include <utility>
#include <logic/file_messages.h>
#include <system/work_notice.h>

namespace desktop
{
namespace
{
constexpr std::chrono::milliseconds PAUSE{500}; /// Android leaves out notifications that come too fast

/// Measuring stops in the background, and looking for photos belongs to an open dialog.
bool isLongWork(core::JobKind kind)
{
    return kind != core::JobKind::Measure && kind != core::JobKind::CheckLookPhotos;
}
}

WorkTasks::WorkTasks(const Shared & shared, std::function<void()> wake_up) :
    m_shared(shared),
    m_subscription(shared.workspace.subscribe([this](const core::Event & event) { handle(event); }))
{
    system::onWorkCancelled([cancelled = m_cancelled, wake_up = std::move(wake_up)](uint64_t job) {
        cancelled->store(job);
        wake_up();
    });
}

WorkTasks::~WorkTasks()
{
    system::onWorkCancelled({});
    m_shared.workspace.unsubscribe(m_subscription);
    if (m_is_shown)
        system::endWork();
}

void WorkTasks::handle(const core::Event & event)
{
    if (event.type != core::EventType::JobChanged)
        return;
    const core::Job * job = m_shared.workspace.jobs().find(event.job);
    if (!job || job->isFinished())
        m_jobs.erase(event.job);
    else if (isLongWork(job->kind))
        m_jobs.insert(event.job);
    m_is_outdated = true;
}

void WorkTasks::update()
{
    if (const uint64_t job = m_cancelled->exchange(0); m_jobs.contains(job))
        static_cast<void>(m_shared.workspace.jobs().cancel(job));
    if (m_jobs.empty())
    {
        m_is_outdated = false;
        if (std::exchange(m_is_shown, false))
            system::endWork();
    }
    else if (m_is_outdated && std::chrono::steady_clock::now() >= m_shown_at + PAUSE)
        show();
}

std::optional<core::Time> WorkTasks::nextDeadline() const
{
    return m_is_outdated ? std::optional(m_shown_at + PAUSE) : std::nullopt;
}

void WorkTasks::show()
{
    m_is_outdated = false;
    const core::Job * job = m_shared.workspace.jobs().find(*m_jobs.begin());
    if (!job)
        return;
    const DialogContent content = describeProgress(m_shared.texts, *job, {});
    system::showWork({.job = job->number,
        .title = content.title,
        .text = content.lines.front(),
        .cancel = job->cancelled ? std::string() : m_shared.texts("button.cancel"),
        .channel = m_shared.texts("work.channel"),
        .percent = int(job->progress() * 100.0f)});
    m_shown_at = std::chrono::steady_clock::now();
    m_is_shown = true;
}
}
