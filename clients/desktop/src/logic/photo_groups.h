#pragma once

#include <functional>
#include <unordered_set>
#include <vector>

namespace desktop
{
struct PhotoGroup
{
    std::vector<int> photos; /// in the order they are shown
    int top = -1; /// the only one that is visible while the group is closed
    bool is_open = false;
};

/// The list between the shown photos and the grid: a closed group has one entry in it. Remembers which groups are open while the photos change.
/// Photos are named by the index of the gallery.
class PhotoGroups
{
public:
    using ChooseTop = std::function<int(const std::vector<int> & photos)>;
    using IsSelected = std::function<bool(int photo)>;

    /// The groups are new, and no photo is in two of them. One keeps the photo on top that it had. A group opens when closing it would hide a selected
    /// photo while others of it are not selected, so that nobody changes another photo than the one that was chosen.
    void arrange(const std::vector<int> & photos, std::vector<std::vector<int>> groups, const ChooseTop & choose_top, const IsSelected & is_selected);
    /// These three count from the next arrange() on.
    void open(const PhotoGroup & group);
    void close(const PhotoGroup & group, int top);
    /// Its photos are in no group any more.
    void takeApart(const PhotoGroup & group);

    /// Without the hidden photos of closed groups.
    const std::vector<int> & entries() const { return m_entries; }
    /// Null when it is in none.
    const PhotoGroup * groupOf(int photo) const;
    /// The other photos of a closed group follow the one on top.
    std::vector<int> withHidden(const std::vector<int> & entries) const;
private:
    std::vector<int> m_entries;
    std::vector<PhotoGroup> m_groups;
    std::vector<int> m_group_of; /// by photo, -1 for none
    std::unordered_set<int> m_opened;
    std::unordered_set<int> m_apart;
};
}
