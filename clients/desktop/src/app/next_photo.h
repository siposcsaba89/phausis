#pragma once

#include <memory>
#include "app/file_tasks.h"
#include "logic/read_ahead.h"

namespace desktop
{
/// Lets the neighbour of the open photo be read ahead, in the direction the user went last. Not when the computer saves
/// energy or is short of memory.
class NextPhoto
{
public:
    NextPhoto(std::shared_ptr<ReadAhead> photos, core::Workspace & workspace, const FileTasks & files, const Gallery & gallery);

    /// The user goes to the next photo (1) or to the one before (-1).
    void go(int step);
    /// Only when the open photo is finished and nothing else waits.
    void prepare();
    void drop();
private:
    std::shared_ptr<ReadAhead> m_photos;
    core::Workspace & m_workspace;
    const FileTasks & m_files;
    const Gallery & m_gallery;
    int m_step = 1;
};
}
