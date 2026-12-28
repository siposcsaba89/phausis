#pragma once

#include <cstddef>
#include <vector>
#include <logic/view.h>

namespace desktop
{
/// Views of several photos that zoom and move together. The zoom and the place are shares of the photo, so photos with another number of
/// pixels or another shape show the same part as far as they can.
class LinkedViews
{
public:
    explicit LinkedViews(size_t count) : m_views(count) {}

    size_t count() const { return m_views.size(); }
    /// Stays at the same address.
    View & view(size_t index) { return m_views[index]; }
    const View & view(size_t index) const { return m_views[index]; }
    /// The one that is zoomed and moved. The others do the same in follow().
    View & leader() { return m_views[m_leader]; }
    const View & leader() const { return m_views[m_leader]; }
    void lead(size_t index);
    void setPhotoSize(size_t index, model::Size size);
    /// Before each frame, after the leader has moved and all sizes are known.
    void follow();
    /// All photos fit again.
    void reset();
private:
    void notePlace();

    std::vector<View> m_views;
    size_t m_leader = 0;
    model::Point m_centre{0.5f, 0.5f}; /// also where the leader cannot go, because its photo ends there
    model::Point m_seen{0.5f, 0.5f}; /// the centre of the leader in the last frame
};
}
