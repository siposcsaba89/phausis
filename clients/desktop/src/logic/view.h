#pragma once

#include <optional>
#include <model/image.h>

namespace desktop
{
struct PixelRect
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    bool operator==(const PixelRect &) const = default;
};

/// Which part of the photo is visible, and where. Belongs to the window and not to the edit.
class View
{
public:
    void setPhoto(model::Size size);
    /// The same photo with another crop. The zoom stays.
    void setPhotoSize(model::Size size);
    void setCanvas(model::Size size);
    model::Size canvas() const;
    model::Size photo() const;

    double fitZoom() const;
    double zoom() const; /// screen pixels for each pixel of the photo
    bool isFit() const;
    /// The zoom changes, by itself or between two fingers.
    bool isMoving() const;
    bool isAnimated() const;
    /// 0 fits the photo into the canvas. The point under the anchor stays where it is.
    void zoomTo(double zoom, model::Point anchor);
    void zoomBy(double factor, model::Point anchor);
    PixelRect areaBetween(model::Point corner, model::Point other) const;
    /// False when less than the smallest side lies on the photo.
    bool zoomToArea(const PixelRect & area, float smallest_side);
    /// At once: what was under the first point comes under the second one, larger by the factor. Until letGo() the view counts as moving.
    void pinch(double factor, model::Point from, model::Point to);
    void letGo();
    void animate(double milliseconds);
    void pan(float x, float y);
    /// This point of the photo, 0 to 1, comes as near to the middle as possible.
    void centreOn(model::Point point);
    /// The middle of what is visible, 0 to 1 of the photo.
    model::Point centre() const;
    /// At once. 0 fits the photo into the canvas. It goes as near to this centre as possible.
    void show(double zoom, model::Point centre);

    /// The visible part of the photo and its size on the screen, in whole pixels.
    model::Rect region() const;
    model::Size size() const;
    /// Where a picture of any region belongs now.
    PixelRect place(const model::Rect & region) const;
    /// 0 to 1 of the photo, or nothing beside it.
    std::optional<model::Point> photoPoint(model::Point canvas_point) const;
private:
    struct Axis
    {
        int length = 0; /// of the whole photo on the screen
        int start = 0; /// first visible pixel
        int visible = 0;
        int offset = 0; /// on the canvas
    };

    struct WayToArea
    {
        double from_zoom = 0.0;
        double from_x = 0.5;
        double from_y = 0.5;
        double to_x = 0.5;
        double to_y = 0.5;
    };

    Axis axis(int photo, int canvas, double centre) const;
    void limitCentre();
    void setZoom(double zoom);

    model::Size m_photo;
    model::Size m_canvas;
    double m_zoom = 0.0;
    double m_centre_x = 0.5;
    double m_centre_y = 0.5;
    double m_target = 0.0;
    model::Point m_anchor;
    std::optional<WayToArea> m_way; /// instead of the anchor
    bool m_moving = false;
    bool m_held = false; /// by two fingers
};
}
