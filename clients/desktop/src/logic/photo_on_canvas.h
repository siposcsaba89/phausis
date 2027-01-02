#pragma once

#include <color/geometry.h>
#include <logic/editor.h>
#include <logic/view.h>

namespace desktop
{
float distance(model::Point a, model::Point b);

/// Where the photo of the editor is on the canvas, for the tools. All but distances need a photo.
class PhotoOnCanvas
{
public:
    explicit PhotoOnCanvas(const Editor & editor);

    /// The whole image on the canvas, and the distance at which the pointer takes something, both in pixels.
    void set(const PixelRect & image, float reach);
    const PixelRect & image() const;
    float reach() const;
    /// A drag begins after it.
    float slack() const;

    color::Geometry geometry() const;
    /// Pixels of the canvas for the width of the sensor.
    float scale() const;
    /// From and to shares of the image.
    model::Point toCanvas(model::Point on_image) const;
    model::Point toImage(model::Point on_canvas) const;
private:
    const Editor & m_editor;
    PixelRect m_image;
    float m_reach = 1.0f;
};
}
