#include "core/gallery_history.h"

#include <algorithm>
#include <utility>

namespace core
{
void GalleryHistory::begin(GroupId group)
{
    m_groups.push_back({group});
    if (m_groups.size() > MAX_GROUPS)
        m_groups.pop_front();
}

void GalleryHistory::add(GroupId group, ChangedPhoto photo)
{
    const auto it = std::ranges::find(m_groups, group, &Group::id);
    if (it != m_groups.end())
        it->photos.push_back(std::move(photo));
}

const std::vector<ChangedPhoto> * GalleryHistory::find(GroupId group) const
{
    const auto it = std::ranges::find(m_groups, group, &Group::id);
    return it == m_groups.end() ? nullptr : &it->photos;
}
}
