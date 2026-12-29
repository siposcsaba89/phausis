#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>
#include <logic/actions.h>
#include <logic/linked_views.h>

namespace desktop
{
/// Some photos of the gallery that the user compares, by their index there: which of them have a place next to each other, and the active
/// one, which all actions are for.
class SideBySide
{
public:
    static constexpr size_t PLACES = 2;

    /// The active one is one of the photos, and the next ones get the other places.
    void start(std::vector<int> photos, int active);
    void clear();
    bool isOpen() const { return !m_photos.empty(); }
    const std::vector<int> & photos() const { return m_photos; }
    /// From left to right.
    std::span<const int> shown() const { return m_shown; }
    /// Not all of them have a place.
    bool hasMore() const { return m_photos.size() > m_shown.size(); }
    int active() const { return isOpen() ? m_shown[m_active] : -1; }
    size_t activePlace() const { return m_active; }
    void choose(size_t place);
    /// The next photo in this direction without a place, for the active one. The others stay.
    std::optional<int> other(int direction) const;
    std::optional<int> otherOf(size_t place, int direction) const;
    void exchange(int direction);
    /// The next photo without a place comes for the active one. False for the last photo, which stays.
    bool takeOut();
    /// Without those that have left the disk.
    void drop(const std::function<bool(int)> & is_gone);

    LinkedViews & views() { return m_views; }
    const LinkedViews & views() const { return m_views; }
private:
    size_t positionOf(int photo) const;
    void remove(int photo);
    /// The place gets another photo, so another one keeps the zoom.
    void leadFromOther(size_t place);

    std::vector<int> m_photos;
    std::vector<int> m_shown;
    size_t m_active = 0;
    LinkedViews m_views{PLACES};
};

/// All others are off while photos are side by side, also those that will be added.
bool worksSideBySide(Action action);

/// The longest side of a picture, so that so many with all their smaller levels fit into a part of the free graphics memory.
int32_t longestSideFor(uint64_t free_memory, size_t pictures);
/// Of a picture with all its smaller levels.
uint64_t textureBytes(model::Size picture);
}
