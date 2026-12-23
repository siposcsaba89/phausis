#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace desktop
{
enum class DrawReason
{
    Start,
    WindowExposed,
    WindowSize,
    WindowState,
    Pointer,
    Key,
    Edit,
    Picture,
    Zoom,
    Gallery, /// other photos, or facts about them
    Thumbnails,
    UiTimer, /// a transition or the caret
    Count
};

std::string_view nameOf(DrawReason reason);

/// The window draws only when there is a reason, and can say which one it was.
class DrawReasons
{
public:
    void add(DrawReason reason);
    bool any() const;
    /// Names of the waiting reasons. The next frame starts without any.
    std::string take();
    /// Frames drawn for this reason so far.
    int count(DrawReason reason) const;
private:
    std::array<bool, size_t(DrawReason::Count)> m_waiting{};
    std::array<int, size_t(DrawReason::Count)> m_counts{};
};
}
