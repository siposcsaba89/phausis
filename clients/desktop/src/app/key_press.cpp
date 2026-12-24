#include "app/key_press.h"

namespace desktop
{
namespace
{
uint32_t specialKey(SDL_Keycode key)
{
    switch (key)
    {
    case SDLK_F11: return KeyPress::F11;
    case SDLK_KP_ENTER: return KeyPress::Return;
    case SDLK_LEFT: return KeyPress::Left;
    case SDLK_RIGHT: return KeyPress::Right;
    case SDLK_UP: return KeyPress::Up;
    case SDLK_DOWN: return KeyPress::Down;
    case SDLK_PAGEUP: return KeyPress::PageUp;
    case SDLK_PAGEDOWN: return KeyPress::PageDown;
    case SDLK_HOME: return KeyPress::Home;
    case SDLK_END: return KeyPress::End;
    case SDLK_F1: return KeyPress::F1;
    case SDLK_F2: return KeyPress::F2;
    case SDLK_F3: return KeyPress::F3;
    case SDLK_F4: return KeyPress::F4;
    case SDLK_F5: return KeyPress::F5;
    case SDLK_F6: return KeyPress::F6;
    case SDLK_F7: return KeyPress::F7;
    case SDLK_F8: return KeyPress::F8;
    case SDLK_F9: return KeyPress::F9;
    case SDLK_F10: return KeyPress::F10;
    case SDLK_F12: return KeyPress::F12;
    case SDLK_APPLICATION: return KeyPress::Menu;
    case SDLK_DELETE: return KeyPress::Delete;
    case SDLK_KP_0: return '0';
    case SDLK_KP_1: return '1';
    case SDLK_KP_2: return '2';
    case SDLK_KP_3: return '3';
    case SDLK_KP_4: return '4';
    case SDLK_KP_5: return '5';
    default: return key;
    }
}
}

KeyPress keyPressOf(const SDL_KeyboardEvent & event)
{
    return {.key = specialKey(event.key),
        .control = (event.mod & SDL_KMOD_CTRL) != 0,
        .shift = (event.mod & SDL_KMOD_SHIFT) != 0,
        .alt = (event.mod & SDL_KMOD_ALT) != 0};
}
}
