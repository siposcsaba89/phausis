#pragma once

#include "logic/view.h"

namespace desktop
{
enum class PopupSide
{
    Left, /// or below when there is no room
    Below /// or above when there is no room
};

/// Where a popup for a control goes. It is always inside the window.
model::Point placePopup(const PixelRect & control, model::Point popup_size, model::Size window, PopupSide side,
    float gap);
/// With a corner at the pointer, and always inside the window.
model::Point placeMenu(model::Point pointer, model::Point menu_size, model::Size window);
}
