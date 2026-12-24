#include "work_log.h"

#include <string_view>
#include <utility>
#include <log/log.h>
#include "common/program.h"

namespace common
{
namespace
{
constexpr size_t MOST_FAILURES = 20;

std::string_view nameOf(core::JobKind kind)
{
    switch (kind)
    {
    case core::JobKind::Export: return "Export";
    case core::JobKind::Change: return "Change";
    case core::JobKind::UndoGroup: return "Undo";
    case core::JobKind::RedoGroup: return "Redo";
    case core::JobKind::Move: return "Move";
    case core::JobKind::Rename: return "Rename";
    case core::JobKind::Recycle: return "Recycle";
    case core::JobKind::MoveJpegs: return "Move JPEGs";
    case core::JobKind::Import: return "Import";
    case core::JobKind::ReadCollection: return "Read collection";
    case core::JobKind::Measure: return "Measure sharpness";
    case core::JobKind::LearnLook: return "Learn look";
    case core::JobKind::CheckLookPhotos: return "Check photos for a look";
    }
    std::unreachable();
}
}

WorkLog::WorkLog(core::Workspace & workspace) :
    m_workspace(workspace), m_subscription(workspace.subscribe([this](const core::Event & event) { handle(event); }))
{
}

WorkLog::~WorkLog()
{
    m_workspace.unsubscribe(m_subscription);
}

void WorkLog::handle(const core::Event & event)
{
    if (event.type == core::EventType::JobChanged)
    {
        if (const core::Job * job = m_workspace.jobs().find(event.job))
            handle(*job);
    }
    else if (const std::string_view problem = problemOf(event.type); !problem.empty())
        logging::warning("{}: {}{}{}", logging::quoted(event.photo.path), problem, event.message.empty() ? "" : ": ", event.message);
}

void WorkLog::handle(const core::Job & job)
{
    const auto [entry, is_new] = m_started.try_emplace(job.number, Clock::now());
    std::optional<Clock::time_point> & started = entry->second;
    if (is_new)
        logging::info("{} {}: {} files", nameOf(job.kind), job.number, job.items.size());
    if (!started || !job.isFinished())
        return;
    size_t done = 0, failed = 0;
    for (const core::JobItem & item : job.items)
    {
        if (!item.result || (!*item.result && item.result->error().code == model::ErrorCode::Cancelled))
            continue;
        ++(*item.result ? done : failed);
        if (!*item.result && failed <= MOST_FAILURES)
            logging::warning("{} {} failed for {}: {} ({})", nameOf(job.kind), job.number, logging::quoted(item.photo.path),
                item.result->error().message, common::nameOf(item.result->error().code));
    }
    logging::info("{} {}: {} done, {} failed{}, {:.1f} s", nameOf(job.kind), job.number, done, failed,
        job.cancelled ? ", cancelled" : "", std::chrono::duration<double>(Clock::now() - *started).count());
    started.reset();
}
}
