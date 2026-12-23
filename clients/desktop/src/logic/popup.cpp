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
}
