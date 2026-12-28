#include "logic/overview_map.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace desktop
{
namespace
{
constexpr float LONGEST_WIDTH = 200.0f; /// dp
constexpr float LONGEST_HEIGHT = 150.0f; /// dp
constexpr float LARGEST_SHARE = 0.28f; /// of the canvas, so the handle of the comparison stays free
constexpr float RIGHT = 12.0f; /// dp to the edge of the canvas
constexpr float BOTTOM = 50.0f; /// dp, above the buttons for the zoom in the editor

bool contains(const PixelRect & area, model::Point point)
{
    return point.x >= area.x && point.x < area.x + area.width && point.y >= area.y && point.y < area.y + area.height;
}
}

OverviewMap::OverviewMap(View & view, std::function<void()> on_change) :
    m_view(&view), m_bottom(BOTTOM), m_on_change(std::move(on_change))
{
}

void OverviewMap::follow(View & view, float bottom)
{
    if (std::exchange(m_view, &view) != &view)
        m_grip.reset();
    m_bottom = bottom;
}

bool OverviewMap::isOn() const
{
    return m_is_on;
}

void OverviewMap::turnOn(bool is_on)
{
    m_is_on = is_on;
    m_grip.reset();
}

void OverviewMap::setScale(float scale)
{
    m_scale = scale;
}

std::optional<PixelRect> OverviewMap::place() const
{
    if (!m_is_on || m_view->region() == model::Rect())
        return std::nullopt;
    const PixelRect photo = m_view->place({});
    const model::Size canvas = m_view->canvas();
    const float width = std::min(LONGEST_WIDTH * m_scale, LARGEST_SHARE * float(canvas.width));
    const float height = std::min(LONGEST_HEIGHT * m_scale, LARGEST_SHARE * float(canvas.height));
    const float size = std::min(width / photo.width, height / photo.height);
    PixelRect place{.width = std::max(1.0f, std::round(photo.width * size)), .height = std::max(1.0f, std::round(photo.height * size))};
    place.x = float(canvas.width) - std::round(RIGHT * m_scale) - place.width;
    place.y = float(canvas.height) - std::round(m_bottom * m_scale) - place.height;
    return place;
}

PixelRect OverviewMap::frame() const
{
    const PixelRect map = place().value_or(PixelRect());
    const model::Rect visible = m_view->region();
    const float left = std::round(map.x + visible.x * map.width), top = std::round(map.y + visible.y * map.height);
    return {left, top, std::round(map.x + (visible.x + visible.width) * map.width) - left,
        std::round(map.y + (visible.y + visible.height) * map.height) - top};
}

bool OverviewMap::press(model::Point point)
{
    const std::optional<PixelRect> map = place();
    if (!map || !contains(*map, point))
        return false;
    const PixelRect visible = frame();
    m_grip = contains(visible, point) ? model::Point{point.x - visible.x - visible.width * 0.5f,
        point.y - visible.y - visible.height * 0.5f} : model::Point();
    move(point);
    return true;
}

void OverviewMap::move(model::Point point)
{
    const std::optional<PixelRect> map = place();
    if (!m_grip || !map)
        return;
    m_view->centreOn({(point.x - m_grip->x - map->x) / map->width, (point.y - m_grip->y - map->y) / map->height});
    m_on_change();
}

void OverviewMap::release()
{
    if (m_grip)
        m_on_change();
    m_grip.reset();
}

bool OverviewMap::isDragging() const
{
    return m_grip.has_value();
}

bool OverviewMap::cancelDrag()
{
    const bool was_dragging = isDragging();
    release();
    return was_dragging;
}
}
