#pragma once

#include <optional>
#include <core/workspace.h>
#include <model/image.h>

namespace desktop
{
/// What the pointer does on the photo while the tool is open. This one leaves everything to the photo, which moves and zooms.
/// Points are pixels of the canvas.
class PhotoTool
{
public:
    virtual ~PhotoTool() = default;

    /// False when the photo cannot be changed.
    virtual bool start() { return true; }
    virtual void stop(bool /*keep*/) {}

    /// False when the press belongs to the photo, which it moves.
    virtual bool press(model::Point /*point*/) { return false; }
    virtual bool canGrab(model::Point /*point*/) const { return false; }
    /// After press(): the smallest movement counts.
    virtual void takeHold() {}
    virtual void move(model::Point /*point*/) {}
    virtual void release() {}
    virtual bool isDragging() const { return false; }
    /// False when nothing moves.
    virtual bool cancelDrag() { return false; }

    virtual bool takesClicks() const { return false; }
    /// A press that press() did not take, without a way.
    virtual void click(model::Point /*point*/) {}
    /// False when the wheel zooms the photo.
    virtual bool turnWheel(float /*steps*/, model::Point /*point*/) { return false; }
    /// The name of the cursor there, or null for the one of the style files.
    virtual const char * cursorAt(model::Point /*point*/) const { return nullptr; }

    virtual std::optional<core::Time> nextDeadline() const { return std::nullopt; }
    virtual void update() {}
};
}
