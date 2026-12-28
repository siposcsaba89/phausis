#include <logic/photo_groups.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace desktop
{
void PhotoGroups::arrange(const std::vector<int> & photos, std::vector<std::vector<int>> groups, const ChooseTop & choose_top,
    const IsSelected & is_selected)
{
    std::unordered_set<int> tops;
    for (const PhotoGroup & group : m_groups)
        tops.insert(group.top);
    m_groups.clear();
    m_group_of.assign(photos.empty() ? 0 : size_t(std::ranges::max(photos)) + 1, -1);
    for (std::vector<int> & group : groups)
    {
        if (std::ranges::any_of(group, [this](int photo) { return m_apart.contains(photo); }))
            continue;
        const auto is_top = [&](int photo) { return tops.contains(photo); };
        const int top = std::ranges::count_if(group, is_top) == 1 ? *std::ranges::find_if(group, is_top) : choose_top(group);
        const size_t selected = size_t(std::ranges::count_if(group, is_selected));
        const bool hides_selected = selected > 0 && selected < group.size() && !(selected == 1 && is_selected(top));
        if (hides_selected)
            m_opened.insert(group.begin(), group.end());
        for (const int photo : group)
            m_group_of[size_t(photo)] = int(m_groups.size());
        const bool is_open = std::ranges::any_of(group, [this](int photo) { return m_opened.contains(photo); });
        m_groups.push_back({std::move(group), top, is_open});
    }
    m_entries.clear();
    for (const int photo : photos)
        if (const PhotoGroup * group = groupOf(photo); !group || group->is_open)
            m_entries.push_back(photo);
        else if (photo == group->photos.front())
            m_entries.push_back(group->top);
}

void PhotoGroups::open(const PhotoGroup & group)
{
    m_opened.insert(group.photos.begin(), group.photos.end());
}

void PhotoGroups::close(const PhotoGroup & group, int top)
{
    for (const int photo : group.photos)
        m_opened.erase(photo);
    m_groups[size_t(m_group_of[size_t(top)])].top = top;
}

void PhotoGroups::takeApart(const PhotoGroup & group)
{
    m_apart.insert(group.photos.begin(), group.photos.end());
}

const PhotoGroup * PhotoGroups::groupOf(int photo) const
{
    const int group = photo < 0 || size_t(photo) >= m_group_of.size() ? -1 : m_group_of[size_t(photo)];
    return group < 0 ? nullptr : &m_groups[size_t(group)];
}

std::vector<int> PhotoGroups::withHidden(const std::vector<int> & entries) const
{
    std::vector<int> photos;
    for (const int photo : entries)
        if (const PhotoGroup * group = groupOf(photo); group && !group->is_open)
            std::ranges::copy(group->photos, std::back_inserter(photos));
        else
            photos.push_back(photo);
    return photos;
}
}
