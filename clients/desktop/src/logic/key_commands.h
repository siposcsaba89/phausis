#pragma once

#include <cstdint>

namespace desktop
{
enum class KeyCommand
{
    None,
    Undo,
    Redo,
    Open,
    Cancel,
    ZoomFit,
    ZoomFull,
    ToggleZoom,
    FullScreen
};

struct KeyPress
{
    enum Special : uint32_t
    {
        Escape = 27,
        F11 = 0x10000
    };

    uint32_t key = 0; /// the lower-case letter of the user's keyboard layout, or a Special
    bool control = false;
    bool shift = false;
    bool alt = false;
};

/// While text is typed, keys without Ctrl belong to the text field.
KeyCommand keyCommand(const KeyPress & press, bool typing);
}
