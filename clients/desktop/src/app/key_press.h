#pragma once

#include <SDL3/SDL_events.h>
#include "logic/actions.h"

namespace desktop
{
KeyPress keyPressOf(const SDL_KeyboardEvent & event);
}
