#pragma once

#include <functional>
#include "gpu/graphics.h"
#include "logic/screen_matrix.h"

namespace desktop
{
using ReadScreen = std::function<ScreenColours(SDL_Window *)>;

/// Keeps the colours of the window right for its screen. Belongs to the main thread and must end before all it was given.
class ScreenColourTasks
{
public:
    ScreenColourTasks(SDL_Window * window, gpu::Graphics & graphics, ReadScreen read, ScreenChoice choice);
    ScreenColourTasks(const ScreenColourTasks &) = delete;
    ScreenColourTasks & operator=(const ScreenColourTasks &) = delete;
private:
    void apply();

    gpu::Graphics & m_graphics;
    ScreenColours m_screen;
    ScreenChoice m_choice;
};
}
