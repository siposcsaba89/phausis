#include "logic/key_commands.h"

namespace desktop
{
namespace
{
KeyCommand clipboardCommand(const KeyPress & press)
{
    if (press.key == 'v')
        return press.shift ? KeyCommand::ChooseSettings : KeyCommand::PasteSettings;
    if (press.shift)
        return KeyCommand::None;
    return press.key == 'a' ? KeyCommand::SelectAll : press.key == 'c' ? KeyCommand::CopySettings : KeyCommand::None;
}

KeyCommand selectingCommand(uint32_t key)
{
    switch (key)
    {
    case KeyPress::Left: return KeyCommand::SelectLeft;
    case KeyPress::Right: return KeyCommand::SelectRight;
    case KeyPress::Up: return KeyCommand::SelectUp;
    case KeyPress::Down: return KeyCommand::SelectDown;
    case KeyPress::PageUp: return KeyCommand::SelectPageUp;
    case KeyPress::PageDown: return KeyCommand::SelectPageDown;
    case KeyPress::Home: return KeyCommand::SelectFirst;
    case KeyPress::End: return KeyCommand::SelectLast;
    default: return KeyCommand::None;
    }
}
}

KeyCommand keyCommand(const KeyPress & press, bool typing)
{
    if (press.key == KeyPress::Escape)
        return KeyCommand::Cancel;
    if (press.key == KeyPress::F11)
        return KeyCommand::FullScreen;
    if (press.key == KeyPress::Menu || (press.key == KeyPress::F10 && press.shift && !press.control && !press.alt))
        return KeyCommand::Menu;
    if (press.alt) // AltGr arrives as Ctrl+Alt and writes characters
        return KeyCommand::None;
    if (press.control)
    {
        switch (press.key)
        {
        case 'z': return press.shift ? KeyCommand::Redo : KeyCommand::Undo;
        case 'y': return press.shift ? KeyCommand::None : KeyCommand::Redo;
        case 'o': return press.shift ? KeyCommand::OpenPhoto : KeyCommand::OpenFolder;
        case 'f': return KeyCommand::Search;
        case 'n': return press.shift ? KeyCommand::NewFolder : KeyCommand::None;
        case 'b': return KeyCommand::ToggleFolders;
        case 'e': return press.shift ? KeyCommand::None : KeyCommand::Export;
        case 'i': return press.shift ? KeyCommand::None : KeyCommand::Import;
        case '0': return KeyCommand::ZoomFit;
        case '1': return KeyCommand::ZoomFull;
        default: return typing ? KeyCommand::None : clipboardCommand(press);
        }
    }
    if (!typing && press.key == 'r')
        return press.shift ? KeyCommand::TurnLeft : KeyCommand::TurnRight;
    if (typing)
        return KeyCommand::None;
    if (press.shift)
        return press.key == 'y' ? KeyCommand::Compare : selectingCommand(press.key);
    switch (press.key)
    {
    case 'z': return KeyCommand::ToggleZoom;
    case 'g': return KeyCommand::ShowGallery;
    case 'e': return KeyCommand::ShowEditor;
    case 'i': return KeyCommand::ToggleInfo;
    case 'j': return KeyCommand::MarkClipping;
    case 'w': return KeyCommand::PickWhiteBalance;
    case 'c': return KeyCommand::Crop;
    case 'q': return KeyCommand::Spots;
    case 'h': return KeyCommand::ToggleCircles;
    case 'y':
    case '\\': return KeyCommand::ShowBefore;
    case '0': return KeyCommand::Rate0;
    case '1': return KeyCommand::Rate1;
    case '2': return KeyCommand::Rate2;
    case '3': return KeyCommand::Rate3;
    case '4': return KeyCommand::Rate4;
    case '5': return KeyCommand::Rate5;
    case 'p': return KeyCommand::Pick;
    case 'x': return KeyCommand::Reject;
    case 'u': return KeyCommand::Unflag;
    case KeyPress::Return: return KeyCommand::Enter;
    case KeyPress::Left: return KeyCommand::Left;
    case KeyPress::Right: return KeyCommand::Right;
    case KeyPress::Up: return KeyCommand::Up;
    case KeyPress::Down: return KeyCommand::Down;
    case KeyPress::PageUp: return KeyCommand::PageUp;
    case KeyPress::PageDown: return KeyCommand::PageDown;
    case KeyPress::Home: return KeyCommand::First;
    case KeyPress::End: return KeyCommand::Last;
    case KeyPress::F2: return KeyCommand::Rename;
    case KeyPress::Delete: return KeyCommand::Recycle;
    default: return KeyCommand::None;
    }
}
}
