#include "app/screen_notes.h"

#include <format>
#include <SDL3/SDL_stdinc.h>
#include <log/log.h>

namespace desktop
{
void noteScreens(SDL_Window * window)
{
    const SDL_DisplayID with_window = SDL_GetDisplayForWindow(window);
    int count = 0;
    SDL_DisplayID * displays = SDL_GetDisplays(&count);
    for (int i = 0; i < count; ++i)
    {
        const char * name = SDL_GetDisplayName(displays[i]);
        const SDL_DisplayMode * mode = SDL_GetCurrentDisplayMode(displays[i]);
        if (mode)
            logging::fact(std::format("Screen{}: {}, {} x {}, {:.0f} Hz, scale {:.0f} %",
                displays[i] == with_window ? " with the window" : "", name ? name : "without a name", mode->w, mode->h,
                mode->refresh_rate, SDL_GetDisplayContentScale(displays[i]) * 100.0f));
    }
    SDL_free(displays);
}
}
