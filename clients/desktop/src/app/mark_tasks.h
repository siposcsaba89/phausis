#pragma once

#include <functional>
#include <vector>
#include <core/photo_changes.h>
#include <core/workspace.h>
#include "app/change_steps.h"
#include "logic/texts.h"

namespace desktop
{
/// Gives photos stars and flags. Also those given in the editor are taken back in the gallery, because they are no part
/// of the edit. Belongs to the main thread. It must end before all it was given.
class MarkTasks
{
public:
    using Photos = std::vector<model::PhotoId>;

    MarkTasks(core::Workspace & workspace, ChangeSteps & steps);
    MarkTasks(const MarkTasks &) = delete;
    MarkTasks & operator=(const MarkTasks &) = delete;

    void set(const Photos & photos, const core::MarkPatch & patch);
private:
    core::Workspace & m_workspace;
    ChangeSteps & m_steps;
};
}
