#pragma once

#include <vector>
#include <color/geometry.h>
#include <model/image.h>
#include "logic/view.h"

namespace desktop
{
/// How an image lies on the canvas.
struct ImageView
{
    color::Geometry geometry;
    Eigen::Affine2d to_canvas = Eigen::Affine2d::Identity(); /// from pixels of the image
};

struct PicturePoint
{
    model::Point canvas;
    model::Point texture; /// 0 to 1 of the picture

    bool operator==(const PicturePoint &) const = default;
};

/// The corners of a shape without dents. Empty: nothing is visible.
using PictureOutline = std::vector<PicturePoint>;

/// The image with the photo around it, upright and as large as the turned photo allows.
ImageView viewWithSurroundings(const color::Geometry & geometry, model::Size canvas, float margin);
/// The image fills the rectangle.
ImageView viewIn(const color::Geometry & geometry, const PixelRect & place);

PictureOutline outlineOf(const PixelRect & place);
/// Where a picture belongs that shows the photo with the first geometry, also when the crop has changed since. The region
/// is the part of its image. What lies outside the image of the view is cut off or not.
PictureOutline outlineOf(const color::Geometry & picture, const model::Rect & region, const ImageView & view, bool cut);
}
