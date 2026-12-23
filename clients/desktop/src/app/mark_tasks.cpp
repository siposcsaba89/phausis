#include "app/mark_tasks.h"

#include <algorithm>
#include "logic/messages.h"

namespace desktop
{
MarkTasks::MarkTasks(core::Workspace & workspace, ChangeSteps & steps) : m_workspace(workspace), m_steps(steps)
{
}

void MarkTasks::set(const Photos & photos, const core::MarkPatch & patch)
{
    if (photos.empty())
        return;
    m_steps.add([this, photos, patch] {
        const model::Result<uint64_t> number = core::startMarking(m_workspace, photos, patch);
        if (!number)
            return m_steps.end();
        m_steps.follow(*number, [this](const core::Job & job) {
            const bool changed = std::ranges::any_of(job.items, [](const core::JobItem & item) {
                return item.result && *item.result && (*item.result)->changed;
            });
            if (changed)
                m_steps.remember(job.group, [](const core::Job & step, bool back) {
                    return describeChange(step, back ? "settings.undone" : "settings.redone");
                });
            return describeChange(job, {});
        });
    });
}
}
