#pragma once

#include <SDL3/SDL_video.h>

namespace desktop
{
/// Writes all screens into the log, and which one has the window.
void noteScreens(SDL_Window * window);
}
