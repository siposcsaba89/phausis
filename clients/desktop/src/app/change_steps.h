#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <vector>
#include <core/jobs.h>
#include <core/workspace.h>
#include "app/job_progress.h"
#include "logic/texts.h"

namespace desktop
{
/// Changes of photos that wait for each other, and the one order in which Ctrl+Z takes back those made from the gallery, of
/// their settings and their names. Belongs to the main thread. It must end before all it was given.
class ChangeSteps
{
public:
    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(Message)> tell;
        std::function<void(const core::Job &)> on_step; /// of Ctrl+Z or Ctrl+Y has ended
    };
    /// What a finished job has taken back or repeated.
    using Describe = std::function<Message(const core::Job & job, bool back)>;

    ChangeSteps(core::Workspace & workspace, JobProgress & progress, Callbacks callbacks);
    ChangeSteps(const ChangeSteps &) = delete;
    ChangeSteps & operator=(const ChangeSteps &) = delete;

    /// The next step waits until end() is called.
    void add(std::function<void()> step);
    void end();
    /// Shows the progress of a job. The function tells the result, and then the step ends.
    void follow(uint64_t job, std::function<Message(const core::Job &)> ended);
    /// Ctrl+Z takes it back next.
    void remember(core::GroupId group, Describe describe);
    void undo();
    bool canUndo() const { return m_done > 0; }
    bool canRedo() const { return m_done < m_groups.size(); }
    void redo();
    bool isIdle() const;
private:
    struct Group
    {
        core::GroupId id;
        Describe describe;
    };

    void runNext();
    void step(bool back);

    core::Workspace & m_workspace;
    JobProgress & m_progress;
    Callbacks m_callbacks;
    std::deque<std::function<void()>> m_steps;
    bool m_is_busy = false;
    std::vector<Group> m_groups;
    size_t m_done = 0; /// so many of them are not taken back
};
}
