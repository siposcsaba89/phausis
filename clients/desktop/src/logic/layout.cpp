#include <logic/layout.h>

#include <algorithm>

namespace desktop
{
bool isLayoutChoice(std::string_view choice, std::span<const Layout> layouts)
{
    return choice == AUTOMATIC_LAYOUT || std::ranges::contains(layouts, choice, &Layout::name);
}

const Layout & layoutFor(std::string_view choice, const Device & device, std::span<const Layout> layouts)
{
    if (const auto chosen = std::ranges::find(layouts, choice, &Layout::name); chosen != layouts.end())
        return *chosen;
    const auto fitting = std::ranges::find(layouts, device.is_touch, &Layout::for_touch);
    return fitting != layouts.end() ? *fitting : layouts.front();
}
}
