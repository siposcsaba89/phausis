#include "app/next_photo.h"

#include <utility>
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr size_t NEEDED_MEMORY = size_t(1) << 30;
}

NextPhoto::NextPhoto(std::shared_ptr<ReadAhead> photos, core::Workspace & workspace, const FileTasks & files,
    const Gallery & gallery) :
    m_photos(std::move(photos)), m_workspace(workspace), m_files(files), m_gallery(gallery)
{
}

void NextPhoto::go(int step)
{
    m_step = step;
}

void NextPhoto::prepare()
{
    if (!m_workspace.jobs().isIdle())
        return;
    const std::optional<int> neighbour = m_files.neighbour(m_step);
    if (!neighbour || !system::hasSparePower() || system::freeMemory() < NEEDED_MEMORY)
        return drop();
    const model::PhotoId photo{m_gallery.photos()[size_t(*neighbour)].stamp.path};
    if (model::isJpegName(photo.path))
        return drop();
    m_photos->prepare(photo, *m_workspace.services().background);
}

void NextPhoto::drop()
{
    m_photos->drop();
}
}
