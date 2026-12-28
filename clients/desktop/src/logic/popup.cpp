#include "logic/popup.h"

#include <algorithm>

namespace desktop
{
model::Point placePopup(const PixelRect & control, model::Point popup_size, model::Size window, PopupSide side,
    float gap)
{
    const auto inside = [gap](float start, float length, int limit) {
        return std::max(gap, std::min(start, float(limit) - gap - length));
    };
    model::Point place{control.x, control.y + control.height + gap};
    if (side == PopupSide::Below)
    {
        place.x += (control.width - popup_size.x) * 0.5f;
        if (place.y + popup_size.y + gap > float(window.height))
            place.y = control.y - gap - popup_size.y;
    }
    else if (const float left = control.x - gap - popup_size.x; left >= gap)
        place = {left, control.y - gap};
    return {inside(place.x, popup_size.x, window.width), inside(place.y, popup_size.y, window.height)};
}

model::Point placeAboveFinger(model::Point finger, float rail_top, model::Point size, model::Size window, float dp)
{
    const float edge = 8.0f * dp;
    const float bottom = std::min(finger.y, rail_top + 8.0f * dp) - 40.0f * dp;
    return {std::max(edge, std::min(finger.x - size.x * 0.5f, float(window.width) - edge - size.x)), std::max(edge, bottom - size.y)};
}

model::Point placeMenu(model::Point pointer, model::Point menu_size, model::Size window)
{
    const auto place = [](float start, float length, int limit) {
        return std::max(0.0f, start + length <= float(limit) ? start : start - length);
    };
    return {place(pointer.x, menu_size.x, window.width), place(pointer.y, menu_size.y, window.height)};
}

ListPlace placeList(const PixelRect & control, model::Point list_size, model::Size window, float gap)
{
    const float below = float(window.height) - control.y - control.height - 2.0f * gap;
    const float above = control.y - 2.0f * gap;
    const bool goes_below = list_size.y <= below || below >= above;
    const float height = std::max(0.0f, std::min(list_size.y, goes_below ? below : above));
    return {{std::max(gap, std::min(control.x, float(window.width) - gap - list_size.x)),
        goes_below ? control.y + control.height + gap : control.y - gap - height}, height};
}
}
