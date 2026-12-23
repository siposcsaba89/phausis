#include "logic/key_commands.h"

namespace desktop
{
KeyCommand keyCommand(const KeyPress & press, bool typing)
{
    if (press.key == KeyPress::Escape)
        return KeyCommand::Cancel;
    if (press.key == KeyPress::F11)
        return KeyCommand::FullScreen;
    if (press.alt) // AltGr arrives as Ctrl+Alt and writes characters
        return KeyCommand::None;
    if (press.control)
    {
        switch (press.key)
        {
        case 'z': return press.shift ? KeyCommand::Redo : KeyCommand::Undo;
        case 'y': return press.shift ? KeyCommand::None : KeyCommand::Redo;
        case 'o': return KeyCommand::Open;
        case '0': return KeyCommand::ZoomFit;
        case '1': return KeyCommand::ZoomFull;
        default: return KeyCommand::None;
        }
    }
    return press.key == 'z' && !typing ? KeyCommand::ToggleZoom : KeyCommand::None;
}
}
