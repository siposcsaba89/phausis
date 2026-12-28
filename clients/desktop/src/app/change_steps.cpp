#include "app/change_steps.h"

#include <utility>
#include <core/photo_changes.h>

namespace desktop
{
namespace
{
/// Most changes end before, and then no dialog flashes up.
constexpr ProgressOptions PROGRESS{.pause = std::chrono::milliseconds(300)};
}

ChangeSteps::ChangeSteps(core::Workspace & workspace, JobProgress & progress, Callbacks callbacks) :
    m_workspace(workspace), m_progress(progress), m_callbacks(std::move(callbacks))
{
}

bool ChangeSteps::isIdle() const
{
    return !m_is_busy;
}

void ChangeSteps::add(std::function<void()> step)
{
    m_steps.push_back(std::move(step));
    runNext();
}

void ChangeSteps::runNext()
{
    if (m_is_busy || m_steps.empty())
        return;
    m_is_busy = true;
    const std::function<void()> next = std::move(m_steps.front());
    m_steps.pop_front();
    next();
}

void ChangeSteps::end()
{
    m_is_busy = false;
    m_callbacks.on_change();
    runNext();
}

void ChangeSteps::follow(uint64_t job, std::function<Message(const core::Job &)> ended)
{
    m_progress.follow(job, [this, ended = std::move(ended)](const core::Job & job) {
        if (Message message = ended(job))
            m_callbacks.tell(std::move(message));
        end();
    }, PROGRESS);
}

void ChangeSteps::remember(core::GroupId group, Describe describe)
{
    m_groups.resize(m_done);
    m_groups.push_back({group, std::move(describe)});
    ++m_done;
}

void ChangeSteps::undo()
{
    add([this] { step(true); });
}

void ChangeSteps::redo()
{
    add([this] { step(false); });
}

void ChangeSteps::step(bool back)
{
    if (back ? m_done == 0 : m_done == m_groups.size())
        return end();
    const Group group = m_groups[back ? --m_done : m_done++];
    const model::Result<uint64_t> job = (back ? core::startUndo : core::startRedo)(m_workspace, group.id);
    if (!job) // the core has forgotten the group, and with it all older ones
    {
        m_groups.clear();
        m_done = 0;
        return end();
    }
    follow(*job, [this, describe = group.describe, back](const core::Job & job) {
        m_callbacks.on_step(job);
        return describe(job, back);
    });
}
}
