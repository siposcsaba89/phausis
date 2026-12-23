#include "logic/picture_place.h"

#include <algorithm>
#include <array>
#include <cmath>
#include "logic/crop_frame.h"

namespace desktop
{
namespace
{
struct Corner
{
    Eigen::Vector2d place;
    Eigen::Vector2d texture;
};

using Shape = std::vector<Corner>;

const std::array<Eigen::Vector2d, 4> CORNERS{Eigen::Vector2d(0.0, 0.0), Eigen::Vector2d(1.0, 0.0),
                                             Eigen::Vector2d(1.0, 1.0), Eigen::Vector2d(0.0, 1.0)};

/// Leaves the side where the distance is not negative.
template <typename Distance>
Shape cutAt(const Shape & shape, Distance distance)
{
    Shape result;
    for (size_t i = 0; i < shape.size(); ++i)
    {
        const Corner & from = shape[i];
        const Corner & to = shape[(i + 1) % shape.size()];
        const double before = distance(from.place), after = distance(to.place);
        if (before >= 0.0)
            result.push_back(from);
        if ((before >= 0.0) != (after >= 0.0))
        {
            const double share = before / (before - after);
            result.push_back({from.place + share * (to.place - from.place),
                              from.texture + share * (to.texture - from.texture)});
        }
    }
    return result;
}
}

ImageView viewWithSurroundings(const color::Geometry & geometry, model::Size canvas, float margin)
{
    const Eigen::Affine2d from_photo = toWholePhoto(geometry).inverse();
    const Eigen::Vector2d photo = wholePhoto(geometry).imageSize().cast<double>();
    Eigen::Vector2d low = from_photo * Eigen::Vector2d(0.0, 0.0), high = low;
    for (const Eigen::Vector2d & share : CORNERS)
    {
        const Eigen::Vector2d corner = from_photo * share.cwiseProduct(photo);
        low = low.cwiseMin(corner);
        high = high.cwiseMax(corner);
    }
    const Eigen::Vector2d area(canvas.width, canvas.height);
    const Eigen::Vector2d room = (area.array() - 2.0 * margin).max(1.0);
    const double scale = std::min(1.0, room.cwiseQuotient(high - low).minCoeff());
    const Eigen::Vector2d start = ((area - scale * (high - low)) / 2.0).array().round();
    return {geometry, Eigen::Translation2d(start - scale * low) * Eigen::Scaling(scale)};
}

ImageView viewIn(const color::Geometry & geometry, const PixelRect & place)
{
    const Eigen::Vector2d size = geometry.imageSize().cast<double>();
    return {geometry, Eigen::Translation2d(place.x, place.y) *
        Eigen::Scaling(place.width / size.x(), place.height / size.y())};
}

PictureOutline outlineOf(const PixelRect & place)
{
    return {{{place.x, place.y}, {0.0f, 0.0f}},
            {{place.x + place.width, place.y}, {1.0f, 0.0f}},
            {{place.x + place.width, place.y + place.height}, {1.0f, 1.0f}},
            {{place.x, place.y + place.height}, {0.0f, 1.0f}}};
}

PictureOutline outlineOf(const color::Geometry & picture, const model::Rect & region, const ImageView & view, bool cut)
{
    const Eigen::Affine2d to_image = view.geometry.imagePixelsToSensor().inverse() * picture.imagePixelsToSensor();
    const Eigen::Vector2d size = picture.imageSize().cast<double>();
    Shape shape;
    for (const Eigen::Vector2d & corner : CORNERS)
        shape.push_back({to_image * Eigen::Vector2d(region.x + corner.x() * region.width,
            region.y + corner.y() * region.height).cwiseProduct(size), corner});
    if (cut)
    {
        const Eigen::Vector2d image = view.geometry.imageSize().cast<double>();
        for (int axis = 0; axis < 2; ++axis)
        {
            shape = cutAt(shape, [axis](const Eigen::Vector2d & point) { return point[axis]; });
            shape = cutAt(shape, [&](const Eigen::Vector2d & point) { return image[axis] - point[axis]; });
        }
    }
    const bool is_upright = view.geometry.framing.angle == picture.framing.angle;
    PictureOutline outline;
    for (const Corner & corner : shape)
    {
        Eigen::Vector2d point = view.to_canvas * corner.place;
        if (is_upright) // whole pixels keep the picture sharp
            point = point.array().round();
        outline.push_back({{float(point.x()), float(point.y())}, {float(corner.texture.x()), float(corner.texture.y())}});
    }
    return outline;
}
}
