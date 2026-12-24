#pragma once

#include "logic/screen_matrix.h"

struct SDL_Window;

namespace desktop::system
{
/// Of the screen that shows most of the window. Takes some milliseconds.
ScreenColours screenColours(SDL_Window * window);
}
