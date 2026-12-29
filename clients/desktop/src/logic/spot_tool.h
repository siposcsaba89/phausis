#pragma once

#include <optional>
#include <vector>
#include <core/spots.h>
#include "logic/editor.h"
#include "logic/photo_tool.h"
#include "logic/view.h"

namespace desktop
{
/// How a spot looks on the canvas, in pixels.
struct SpotMark
{
    model::Point centre;
    float radius = 0.0f;
    std::optional<model::Point> source = {}; /// only of the selected spot
    bool operator==(const SpotMark &) const = default;
};

/// Adds, moves and removes the round places of the photo in the editor that are repaired. Each change is one step of its
/// history.
class SpotTool final : public PhotoTool
{
public:
    enum class Part
    {
        Target,
        Edge,
        Source
    };

    explicit SpotTool(Editor & editor);

    bool start() override;
    /// The whole image on the canvas, and the distance at which the pointer takes a circle, both in pixels.
    void setCanvas(const PixelRect & image, float reach);

    std::optional<Part> partAt(model::Point point) const;
    bool press(model::Point point) override;
    bool canGrab(model::Point point) const override;
    void takeHold() override;
    void move(model::Point point) override;
    void release() override;
    bool isDragging() const override;
    bool cancelDrag() override;
    bool takesClicks() const override;
    /// Repairs the place that was clicked.
    void click(model::Point point) override;
    /// The change ends a moment after the last step.
    bool turnWheel(float steps, model::Point point) override;
    const char * cursorAt(model::Point point) const override;
    std::optional<core::Time> nextDeadline() const override;
    void update() override;

    /// By the steps of a wheel.
    void resizeSelected(float steps);
    void removeSelected();
    std::optional<size_t> selected() const;
    void toggleCircles();
    bool showsCircles() const;
    std::vector<SpotMark> marks() const;
private:
    struct Drag
    {
        Part part;
        model::Point start;
        model::Point grab; /// from the pointer to the centre of the circle
        float slack;
        bool moved = false;
    };
    struct Found
    {
        size_t index;
        Part part;
    };

    const model::Spots & spots() const;
    std::optional<Found> find(model::Point point) const;
    float scale() const; /// pixels of the canvas for the width of the sensor
    model::Point onCanvas(model::Point on_sensor) const;
    model::Point onSensor(model::Point on_canvas) const;
    void set(const model::Spot & spot);
    void resize(float radius);
    void resizeBy(size_t index, float steps);

    Editor & m_editor;
    PixelRect m_image;
    float m_reach = 1.0f;
    float m_radius = model::Spot().radius; /// of the next spot
    std::optional<size_t> m_selected; /// can be a spot that is not there yet
    std::optional<Drag> m_drag;
    std::optional<core::Time> m_wheel_end;
    std::optional<core::Time> m_clicked;
    model::Point m_click;
    bool m_shows_circles = true;
};
}
