#include "app/main_loop.h"
#include <model/program_name.h>

namespace desktop
{
SdlSession::SdlSession()
{
    SDL_SetAppMetadata(model::PROGRAM_NAME, nullptr, model::PROGRAM_NAME);
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0"); // the program can ask first
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
        m_error = SDL_GetError();
}

SdlSession::~SdlSession()
{
    SDL_Quit();
}

const std::string & SdlSession::error() const
{
    return m_error;
}

WakeUp::WakeUp() :
    m_type(SDL_RegisterEvents(1))
{
}

std::function<void()> WakeUp::signal() const
{
    return [type = m_type, pending = m_pending] {
        if (pending->exchange(true))
            return;
        SDL_Event event{};
        event.type = type;
        // SDL_PushEvent() would wait for the watchers, and one of them waits for this thread when the program leaves the screen
        if (SDL_PeepEvents(&event, 1, SDL_ADDEVENT, 0, 0) != 1)
            pending->store(false);
    };
}

bool WakeUp::take(const SDL_Event & event)
{
    if (event.type != m_type)
        return false;
    m_pending->store(false);
    return true;
}
}
