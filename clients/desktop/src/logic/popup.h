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
/// The value of a slider, seen above the finger that moves it.
model::Point placeAboveFinger(model::Point finger, float rail_top, model::Point size, model::Size window, float dp);
/// With a corner at the pointer, and always inside the window.
model::Point placeMenu(model::Point pointer, model::Point menu_size, model::Size window);

struct ListPlace
{
    model::Point corner;
    float height = 0.0f; /// can be less than the list needs, then it scrolls
};

/// Below the control of a drop-down list, or above when there is more room.
ListPlace placeList(const PixelRect & control, model::Point list_size, model::Size window, float gap);
}
