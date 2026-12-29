#pragma once

#include <optional>
#include "logic/view.h"

namespace desktop
{
/// The line between the photo before its edits and the photo with them. It keeps its share of the visible part of the
/// photo, so it cannot be lost when the photo moves. Pixels are those of the canvas.
class CompareLine
{
public:
    void centre();
    /// The visible part of the photo, and how near to its sides the line can go.
    void setRoom(const PixelRect & photo, float margin);
    const PixelRect & room() const;
    float position() const; /// a whole pixel

    void press(float x);
    /// False when the line stays on its pixel.
    bool move(float x);
    void release();
    void cancelDrag();
    bool isDragging() const;
private:
    float limited(float x) const;

    PixelRect m_room;
    float m_margin = 0.0f;
    float m_share = 0.5f;
    float m_share_before = 0.5f;
    std::optional<float> m_grip; /// from the pointer to the line
};

/// The part of the photo inside the canvas.
PixelRect visiblePart(const PixelRect & photo, model::Size canvas);
}
