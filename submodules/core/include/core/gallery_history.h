#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <vector>
#include <model/photo.h>
#include "core/history.h"
#include "core/mark.h"

namespace core
{
struct MarkChange
{
    Mark before;
    Mark after;
};

struct ChangedPhoto
{
    model::PhotoId photo;
    std::optional<MarkChange> mark = {}; /// empty: its edit was changed
};

/// The photos each change to several photos has changed, only while the program runs. A program that opens its workspace
/// again passes it on. Belongs to the main thread.
class GalleryHistory
{
public:
    static constexpr size_t MAX_GROUPS = 100; /// older ones are forgotten

    void begin(GroupId group);
    void add(GroupId group, ChangedPhoto photo);
    /// The photo has a new path now.
    void rename(const model::PhotoId & from, const model::PhotoId & to);
    /// Null for a group of an earlier run or one that was forgotten.
    const std::vector<ChangedPhoto> * find(GroupId group) const;
private:
    struct Group
    {
        GroupId id;
        std::vector<ChangedPhoto> photos = {};
    };

    std::deque<Group> m_groups;
};
}
