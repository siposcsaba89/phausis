#pragma once

#include <cstdint>

namespace desktop
{
enum class KeyCommand
{
    None,
    Undo,
    Redo,
    OpenFolder,
    OpenPhoto,
    Cancel,
    ZoomFit,
    ZoomFull,
    ToggleZoom,
    FullScreen,
    ShowGallery,
    ShowEditor,
    Search,
    ToggleFolders,
    ToggleInfo,
    MarkClipping,
    PickWhiteBalance,
    Crop,
    Spots,
    ToggleCircles,
    RemoveSpot, /// Delete while the tool is open
    ShowBefore,
    Compare,
    TurnLeft,
    TurnRight,
    Left,
    Right,
    Up,
    Down,
    PageUp,
    PageDown,
    First,
    Last,
    Enter,
    SelectLeft, /// all the way there. In the order of the commands above
    SelectRight,
    SelectUp,
    SelectDown,
    SelectPageUp,
    SelectPageDown,
    SelectFirst,
    SelectLast,
    SelectAll,
    CopySettings,
    PasteSettings,
    ChooseSettings,
    Rename,
    Recycle,
    Menu,
    Export,
    Import,
    NewFolder,
    Rate0, /// takes the stars away
    Rate1,
    Rate2,
    Rate3,
    Rate4,
    Rate5,
    Pick,
    Reject,
    Unflag
};

struct KeyPress
{
    enum Special : uint32_t
    {
        Escape = 27,
        Return = 13,
        F11 = 0x10000,
        Left,
        Right,
        Up,
        Down,
        PageUp,
        PageDown,
        Home,
        End,
        F2,
        F10,
        Menu,
        Delete
    };

    uint32_t key = 0; /// the lower-case letter of the user's keyboard layout, or a Special
    bool control = false;
    bool shift = false;
    bool alt = false;
};

/// While text is typed, keys without Ctrl belong to the text field.
KeyCommand keyCommand(const KeyPress & press, bool typing);
}
