#include "app/screen_colour_tasks.h"

#include <cstdio>
#include <utility>

namespace desktop
{
ScreenColourTasks::ScreenColourTasks(SDL_Window * window, gpu::Graphics & graphics, ReadScreen read, ScreenChoice choice) :
    m_graphics(graphics), m_screen(read(window)), m_choice(choice)
{
    apply();
}

void ScreenColourTasks::apply()
{
    if (const auto done = m_graphics.convertColours(chooseConversion(m_screen, m_choice).matrix); !done)
        std::fprintf(stderr, "%s\n", done.error().message.c_str());
}
}
