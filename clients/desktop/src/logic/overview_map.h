#pragma once

#include <functional>
#include <optional>
#include "logic/photo_tool.h"
#include "logic/view.h"

namespace desktop
{
/// The small whole photo in a corner while only a part of it is visible, with a frame around this part. A press or a drag in
/// it moves the view. It works beside the open tool.
class OverviewMap final : public PhotoTool
{
public:
    static constexpr float BOTTOM = 50.0f; /// dp, above the buttons for the zoom in the editor

    OverviewMap(View & view, std::function<void()> on_change);

    /// Belongs to this view from now on, above so many dp at the lower edge of its canvas. The view has to stay at its address.
    void follow(View & view, float bottom = BOTTOM);

    /// The user wants to see it. This belongs to the window and not to the edit.
    bool isOn() const;
    void turnOn(bool is_on);
    /// Pixels of a dp.
    void setScale(float scale);

    /// Pixels of the canvas. Nothing while it is hidden.
    std::optional<PixelRect> place() const;
    /// Of the visible part, inside the place.
    PixelRect frame() const;

    bool press(model::Point point) override;
    void move(model::Point point) override;
    void release() override;
    bool isDragging() const override;
    bool cancelDrag() override;
private:
    View * m_view;
    float m_bottom = BOTTOM;
    std::function<void()> m_on_change;
    bool m_is_on = true;
    float m_scale = 1.0f;
    std::optional<model::Point> m_grip; /// from the middle of the frame to the pointer
};
}
