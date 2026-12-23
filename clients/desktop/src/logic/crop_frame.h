#pragma once

#include <optional>
#include <color/geometry.h>

namespace desktop
{
/// A part of the border of a frame: -1, 0 or 1 to the right and down. {0, 0} is the inside.
struct FramePart
{
    int x = 0;
    int y = 0;

    bool operator==(const FramePart &) const = default;
};

/// In pixels of an image.
struct Frame
{
    Eigen::Vector2d corner{0.0, 0.0};
    Eigen::Vector2d size{0.0, 0.0};
};

/// The same photo without crop and angle, but with its turn.
color::Geometry wholePhoto(color::Geometry geometry);
/// From pixels of the image to those of the whole photo.
Eigen::Affine2d toWholePhoto(const color::Geometry & geometry);

/// Changes the frame around the image by a way in its pixels. The result stays inside the photo.
Frame moveFrame(const color::Geometry & geometry, const Eigen::Vector2d & way);
/// The opposite side stays where it is. The ratio is width to height.
Frame resizeFrame(const color::Geometry & geometry, FramePart part, const Eigen::Vector2d & way,
    std::optional<double> ratio, double smallest_side);
/// The largest frame with this ratio in the middle of the image.
Frame largestFrame(const color::Geometry & geometry, double ratio);
color::Crop cropOf(const color::Geometry & geometry, const Frame & frame);
}
