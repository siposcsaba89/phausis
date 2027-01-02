#pragma once

#include <optional>
#include <vector>
#include <logic/editor.h>
#include <logic/photo_on_canvas.h>
#include <logic/photo_tool.h>

namespace desktop
{
/// How a gradient looks on the canvas, in pixels.
struct GradientMark
{
    struct Line
    {
        std::vector<model::Point> points;
        bool closed = false;
        bool is_full = false; /// the effect is full from there on
        bool operator==(const Line &) const = default;
    };
    model::Point middle;
    std::vector<Line> lines = {}; /// only of the selected one, as the handles
    std::vector<model::Point> handles = {};
    std::optional<model::Point> turn = {}; /// the handle that turns it
    bool operator==(const GradientMark &) const = default;
};

enum class GradientShape
{
    Linear,
    Radial
};

/// Draws, moves and removes the gradients of the photo in the editor. Each change is one step of its history.
class GradientTool final : public PhotoTool
{
public:
    explicit GradientTool(Editor & editor);

    bool start() override;
    /// The whole image on the canvas, and the distance at which the pointer takes a handle, both in pixels.
    void setCanvas(const PixelRect & image, float reach);

    /// The next drag draws one. The same shape again takes it back.
    void chooseShape(GradientShape shape);
    std::optional<GradientShape> chosenShape() const;
    /// False when none was chosen.
    bool dropShape();
    bool canAdd() const;

    bool press(model::Point point) override;
    bool canGrab(model::Point point) const override;
    void takeHold() override;
    void move(model::Point point) override;
    void release() override;
    bool isDragging() const override;
    bool cancelDrag() override;
    bool takesClicks() const override;
    /// Beside all gradients: none is selected.
    void click(model::Point point) override;
    const char * cursorAt(model::Point point) const override;

    void removeSelected();
    std::optional<size_t> selected() const;
    /// Null without one.
    const model::LocalAdjustment * selectedGradient() const;
    void turnInsideOut();
    bool worksOutside() const;
    void toggleLines();
    bool showsLines() const;
    std::vector<GradientMark> marks() const;
private:
    enum class Part
    {
        Middle,
        Start,
        End,
        Right,
        Left,
        Below,
        Above,
        Turn
    };
    struct Handle
    {
        Part part;
        model::Point place;
    };
    struct Drag
    {
        Part part;
        model::Point start;
        float slack;
        model::LocalAdjustment before; /// on the image
        bool moved = false;
    };
    struct Found
    {
        size_t index;
        Part part;
    };

    const model::LocalAdjustments & gradients() const;
    std::optional<Found> find(model::Point point) const;
    /// Both with the gradient on the image.
    std::vector<Handle> handlesOf(const model::LocalAdjustment & gradient) const;
    GradientMark markOf(const model::LocalAdjustment & gradient, bool is_selected) const;
    void moveLinear(model::LinearShape & shape, model::Point point) const;
    void moveRadial(model::RadialShape & shape, model::Point point) const;
    void draw(model::Point point);
    GradientMark::Line lineAcross(model::Point through, model::Point direction, bool is_full) const;

    Editor & m_editor;
    PhotoOnCanvas m_canvas;
    std::optional<size_t> m_selected; /// can be a gradient that is not there yet
    std::optional<GradientShape> m_shape; /// of the next one
    std::optional<Drag> m_drag;
    std::optional<model::Point> m_turned_to; /// from the centre, so that the handle stays on the side of the pointer
    std::optional<model::Point> m_draw_start;
    std::optional<model::LocalAdjustment> m_drawn; /// on the image
    bool m_shows_lines = true;
};
}
