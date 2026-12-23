#include "app/main_loop.h"

namespace desktop
{
SdlSession::SdlSession()
{
    SDL_SetAppMetadata("PixelLight", nullptr, "PixelLight");
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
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
        if (!SDL_PushEvent(&event))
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
