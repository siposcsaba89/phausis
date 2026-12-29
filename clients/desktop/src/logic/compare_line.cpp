#include "logic/compare_line.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace desktop
{
void CompareLine::centre()
{
    m_share = 0.5f;
    m_grip.reset();
}

void CompareLine::setRoom(const PixelRect & photo, float margin)
{
    m_room = photo;
    m_margin = std::min(margin, photo.width * 0.5f);
}

const PixelRect & CompareLine::room() const
{
    return m_room;
}

float CompareLine::position() const
{
    return std::round(limited(m_room.x + m_share * m_room.width));
}

void CompareLine::press(float x)
{
    m_grip = position() - x;
    m_share_before = m_share;
}

bool CompareLine::move(float x)
{
    if (!m_grip || m_room.width <= 0.0f)
        return false;
    const float old = position();
    m_share = (limited(x + *m_grip) - m_room.x) / m_room.width;
    return position() != old;
}

void CompareLine::release()
{
    m_grip.reset();
}

void CompareLine::cancelDrag()
{
    if (std::exchange(m_grip, std::nullopt))
        m_share = m_share_before;
}

bool CompareLine::isDragging() const
{
    return m_grip.has_value();
}

float CompareLine::limited(float x) const
{
    return std::clamp(x, m_room.x + m_margin, std::max(m_room.x + m_margin, m_room.x + m_room.width - m_margin));
}

PixelRect visiblePart(const PixelRect & photo, model::Size canvas)
{
    const float left = std::max(photo.x, 0.0f), top = std::max(photo.y, 0.0f);
    const float right = std::min(photo.x + photo.width, float(canvas.width));
    const float bottom = std::min(photo.y + photo.height, float(canvas.height));
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}
}
