#include "app/window_place.h"

#include <algorithm>
#include <memory>
#include <span>
#include <string_view>

namespace desktop
{
namespace
{
constexpr int SEEN_WIDTH = 200;
constexpr int SEEN_HEIGHT = 100;

/// Wayland does not tell a program where its window is.
bool knowsPosition()
{
    const char * driver = SDL_GetCurrentVideoDriver();
    return driver && std::string_view(driver) != "wayland";
}

/// The screen could have been unplugged. The upper edge has the title bar.
bool isSeen(const SDL_Rect & window)
{
    int count = 0;
    const std::unique_ptr<SDL_DisplayID, decltype(&SDL_free)> displays(SDL_GetDisplays(&count), SDL_free);
    return displays && std::ranges::any_of(std::span(displays.get(), size_t(count)), [&](SDL_DisplayID display) {
        SDL_Rect usable{}, seen{};
        const SDL_Rect top{window.x, window.y, window.w, SEEN_HEIGHT};
        return SDL_GetDisplayUsableBounds(display, &usable) && SDL_GetRectIntersection(&top, &usable, &seen) && seen.w >= SEEN_WIDTH &&
            seen.h >= SEEN_HEIGHT / 2;
    });
}
}

WindowPlace::WindowPlace(const common::WindowPlace & stored, model::Size smallest)
{
    if (stored.width <= 0 || stored.height <= 0)
        return;
    const SDL_Rect wanted{stored.x, stored.y, std::max(stored.width, smallest.width), std::max(stored.height, smallest.height)};
    const bool has_position = stored.has_position && knowsPosition() && isSeen(wanted);
    m_normal = {.width = wanted.w, .height = wanted.h, .has_position = has_position, .x = has_position ? wanted.x : 0,
        .y = has_position ? wanted.y : 0};
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(has_position ? SDL_GetDisplayForRect(&wanted) : SDL_GetPrimaryDisplay(), &usable))
    {
        m_normal.width = std::min(m_normal.width, usable.w);
        m_normal.height = std::min(m_normal.height, usable.h);
    }
}

void WindowPlace::begin(SDL_Window & window)
{
    if (m_normal.width <= 0)
        SDL_GetWindowSize(&window, &m_normal.width, &m_normal.height);
}

void WindowPlace::look(SDL_Window & window)
{
    if (SDL_GetWindowFlags(&window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))
        return;
    SDL_GetWindowSize(&window, &m_normal.width, &m_normal.height);
    m_normal.has_position = knowsPosition() && SDL_GetWindowPosition(&window, &m_normal.x, &m_normal.y);
}

void WindowPlace::handle(SDL_Window & window, const SDL_Event & event)
{
    if (event.type == SDL_EVENT_WINDOW_SHOWN || event.type == SDL_EVENT_WINDOW_RESIZED || event.type == SDL_EVENT_WINDOW_MOVED)
        look(window);
}

common::WindowPlace WindowPlace::of(SDL_Window & window)
{
    look(window);
    common::WindowPlace place = m_normal;
    place.is_maximised = SDL_GetWindowFlags(&window) & SDL_WINDOW_MAXIMIZED;
    return place;
}
}
