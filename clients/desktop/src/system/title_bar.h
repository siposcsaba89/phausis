#pragma once

#include <cstddef>
#include <functional>
#include <vector>

struct SDL_Window;

namespace desktop::system
{
/// Lets the window draw its own title bar, while the system still moves, snaps and resizes the window. Must end before
/// the window.
class TitleBar
{
public:
    enum class Area
    {
        Content,
        Drag,
        Maximise
    };

    TitleBar() = default;
    ~TitleBar();
    TitleBar(const TitleBar &) = delete;
    TitleBar & operator=(const TitleBar &) = delete;

    /// False when the window keeps its native title bar. The positions are pixels in the window.
    bool install(SDL_Window * window, std::function<Area(int x, int y)> area_at, std::function<void()> on_change);
    void remove();
    /// The system handles the mouse over the part that moves the window, so its look has to come from here too.
    bool isHovered() const;
    /// The system handles the mouse over the maximise button, so its look has to come from here.
    bool isMaximiseHovered() const;
    bool isMaximisePressed() const;

    /// Around a full-screen phase, which would lose the place of the window.
    void savePlacement();
    void restorePlacement();
private:
    struct Native;

    void setMouse(bool over_bar, bool over_maximise, bool pressed);

    void * m_window = nullptr;
    std::function<Area(int x, int y)> m_area_at;
    std::function<void()> m_on_change;
    bool m_over_bar = false;
    bool m_over_maximise = false;
    bool m_pressed = false;
    std::vector<std::byte> m_placement;
};
}
