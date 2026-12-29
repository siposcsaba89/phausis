#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>
#include <common/settings.h>
#include <model/geometry.h>

namespace desktop
{
/// Where the window was when the program ended. A maximised window also remembers the size it has otherwise.
class WindowPlace
{
public:
    WindowPlace() = default;
    /// Fits the place to the screens of now.
    WindowPlace(const common::WindowPlace & stored, model::Size smallest);
    /// Without the maximising. Empty when nothing is known.
    const common::WindowPlace & normal() const { return m_normal; }
    /// A window that is maximised at once has this size otherwise.
    void begin(SDL_Window & window);
    void handle(SDL_Window & window, const SDL_Event & event);
    /// While the window is still shown.
    common::WindowPlace of(SDL_Window & window);
private:
    void look(SDL_Window & window);

    common::WindowPlace m_normal;
};
}
