#include <logic/linked_views.h>

#include <algorithm>

namespace desktop
{
namespace
{
int longSide(const View & view)
{
    return std::max({1, view.photo().width, view.photo().height});
}
}

void LinkedViews::notePlace()
{
    const model::Point now = leader().centre();
    if (now.x != m_seen.x)
        m_centre.x = now.x;
    if (now.y != m_seen.y)
        m_centre.y = now.y;
    m_seen = now;
}

void LinkedViews::follow()
{
    if (leader().isFit())
        m_centre = m_seen = {0.5f, 0.5f};
    else
        notePlace();
    const double length = leader().isFit() ? 0.0 : leader().zoom() * longSide(leader());
    for (size_t i = 0; i < m_views.size(); ++i)
        if (i != m_leader)
            m_views[i].show(length / longSide(m_views[i]), m_centre);
}

void LinkedViews::lead(size_t index)
{
    if (index == m_leader)
        return;
    follow();
    m_leader = index;
    m_seen = leader().centre();
    follow();
}

void LinkedViews::setPhotoSize(size_t index, model::Size size)
{
    View & changed = m_views[index];
    if (changed.photo() == size)
        return;
    if (index != m_leader)
        return changed.setPhotoSize(size);
    notePlace();
    changed.setPhotoSize(size);
    if (!changed.isFit() && !changed.isMoving())
        changed.show(changed.zoom(), m_centre);
    m_seen = changed.centre();
}

void LinkedViews::reset()
{
    for (View & view : m_views)
        view = {};
    m_leader = 0;
    m_centre = m_seen = {0.5f, 0.5f};
}
}
