#pragma once

#include <optional>
#include <string_view>
#include <vector>
#include "logic/crop_frame.h"
#include "logic/editor.h"
#include "logic/photo_tool.h"
#include "logic/picture_place.h"

namespace desktop
{
enum class CropRatio
{
    Free,
    Original,
    Square,
    ThreeToTwo,
    FourToThree,
    SixteenToNine
};

/// Changes crop, angle and turn of the photo in the editor, as one step of its history. It has a small history of its own
/// until then. The angle moves with the slider of the editor.
class CropTool final : public PhotoTool
{
public:
    explicit CropTool(Editor & editor);

    bool start() override;
    void stop(bool keep) override;
    bool isOpen() const;

    /// In pixels: the space around the photo, and the distance at which the pointer takes the frame.
    void setCanvas(model::Size canvas, float margin, float reach);
    ImageView view() const;
    PixelRect frame() const;
    /// Of the whole photo on the canvas.
    model::Size pictureSize() const;

    std::optional<FramePart> partAt(model::Point point) const;
    /// Always true, because the photo stays where it is.
    bool press(model::Point point) override;
    bool canGrab(model::Point point) const override;
    void takeHold() override;
    void move(model::Point point) override;
    void release() override;
    bool isDragging() const override;
    /// Also the drag or the held key of the angle.
    bool cancelDrag() override;
    /// The tool always shows the whole photo.
    bool turnWheel(float steps, model::Point point) override;
    const char * cursorAt(model::Point point) const override;
    /// Call it when a change outside of this class has ended.
    void remember();

    void undo();
    void redo();
    /// What undo() and redo() would change, or nothing.
    std::optional<model::ParamId> undoSetting() const;
    std::optional<model::ParamId> redoSetting() const;

    CropRatio ratio() const;
    /// The frame becomes the largest one inside the last frame of another origin, so trying several does not shrink it.
    void chooseRatio(CropRatio ratio);
    void swapSides();
    void turn(int quarters);
    void reset();
    bool canReset() const;
private:
    struct Step
    {
        model::EditPatch patch;
        model::ParamId setting = model::ParamId::crop;
        CropRatio ratio = CropRatio::Free;
        bool tall = false;
    };
    struct Drag
    {
        FramePart part;
        model::Point start;
        ImageView view;
        float slack;
        bool moved = false;
    };

    color::Framing framing() const;
    color::Geometry geometry(const color::Framing & framing) const;
    void set(model::ParamId id, model::ParamValue value);
    void setFrame(const color::Geometry & geometry, const Frame & frame);
    void fit(double ratio);
    std::optional<double> wantedRatio() const;
    void goTo(size_t step);

    Editor & m_editor;
    model::Size m_canvas;
    float m_margin = 0.0f;
    float m_reach = 0.0f;
    CropRatio m_ratio = CropRatio::Free;
    bool m_tall = false; /// 2:3 instead of 3:2
    std::optional<color::Crop> m_fitted; /// made by a ratio
    color::Crop m_fitted_from;
    std::vector<Step> m_steps;
    size_t m_step = 0;
    std::optional<Drag> m_drag;
};
}
