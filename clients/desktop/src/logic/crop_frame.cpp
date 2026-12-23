#include "logic/crop_frame.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace desktop
{
namespace
{
constexpr double SAME_SIZE = 2.0; /// pixels
constexpr double TOLERANCE = 1e-3; /// pixels
constexpr float ROUNDING = 1e-5f; /// of a share of the photo

struct Photo
{
    Eigen::Affine2d from_image;
    Eigen::Vector2d size;
};

Photo photoOf(const color::Geometry & geometry)
{
    return {toWholePhoto(geometry), wholePhoto(geometry).imageSize().cast<double>()};
}

/// The share of a way that stays on the photo. The start and the way are in pixels of the image.
double shareInside(const Photo & photo, const Eigen::Vector2d & start, const Eigen::Vector2d & way)
{
    const Eigen::Vector2d from = photo.from_image * start;
    const Eigen::Vector2d step = photo.from_image.linear() * way;
    double share = 1.0;
    for (int axis = 0; axis < 2; ++axis)
        if (step[axis] != 0.0)
        {
            const double room = step[axis] > 0.0 ? photo.size[axis] - from[axis] : from[axis];
            share = std::min(share, std::max(room, TOLERANCE) / std::abs(step[axis]));
        }
    return share;
}

double shareInside(const Photo & photo, const Eigen::Vector2d & start, std::initializer_list<Eigen::Vector2d> ways)
{
    double share = 1.0;
    for (const Eigen::Vector2d & way : ways)
        share = std::min(share, shareInside(photo, start, way));
    return share;
}

/// Whole pixels, so that the finished image has exactly this ratio.
Eigen::Vector2d rounded(const Eigen::Vector2d & size, std::optional<double> ratio)
{
    const Eigen::Vector2d whole = (size.array() + 1e-6).floor().max(1.0);
    return ratio ? Eigen::Vector2d(whole.x(), std::max(1.0, std::round(whole.x() / *ratio))) : whole;
}
}

color::Geometry wholePhoto(color::Geometry geometry)
{
    geometry.framing = {.turn = geometry.framing.turn};
    return geometry;
}

Eigen::Affine2d toWholePhoto(const color::Geometry & geometry)
{
    return wholePhoto(geometry).imagePixelsToSensor().inverse() * geometry.imagePixelsToSensor();
}

Frame moveFrame(const color::Geometry & geometry, const Eigen::Vector2d & way)
{
    const Photo photo = photoOf(geometry);
    const Eigen::Vector2d size = geometry.imageSize().cast<double>();
    const Eigen::Vector2d nearest = (photo.from_image.linear().cwiseAbs() * size / 2.0).cwiseMin(photo.size / 2.0);
    const Eigen::Vector2d centre = (photo.from_image * Eigen::Vector2d(size / 2.0 + way)).cwiseMax(nearest)
        .cwiseMin(photo.size - nearest);
    return {photo.from_image.inverse() * centre - size / 2.0, size};
}

Frame resizeFrame(const color::Geometry & geometry, FramePart part, const Eigen::Vector2d & way,
    std::optional<double> ratio, double smallest_side)
{
    const Photo photo = photoOf(geometry);
    const Eigen::Vector2d old = geometry.imageSize().cast<double>();
    const Eigen::Vector2d side(part.x, part.y);
    const Eigen::Vector2d anchor = (old - side.cwiseProduct(old)) / 2.0;
    const Eigen::Vector2d smallest = old.cwiseMin(smallest_side);
    Eigen::Vector2d size = (old + side.cwiseProduct(way)).cwiseMax(smallest);
    if (ratio)
    {
        double height = part.y == 0 ? size.x() / *ratio : part.x == 0 ? size.y() :
            (size.x() * *ratio + size.y()) / (*ratio * *ratio + 1.0);
        height = std::max({height, smallest.x() / *ratio, smallest.y()});
        size = {height * *ratio, height};
    }
    else if (part.x != 0 && part.y != 0)
    {
        const Eigen::Vector2d wanted = photo.from_image * Eigen::Vector2d(anchor + side.cwiseProduct(size));
        const Eigen::Vector2d nearest = wanted.cwiseMax(0.0).cwiseMin(photo.size);
        size = side.cwiseProduct(photo.from_image.inverse() * nearest - anchor).cwiseMax(smallest);
        size.x() *= shareInside(photo, anchor, Eigen::Vector2d(side.x() * size.x(), 0.0));
        size.y() *= shareInside(photo, anchor, Eigen::Vector2d(0.0, side.y() * size.y()));
    }

    if (part.x != 0 && part.y != 0)
        size *= shareInside(photo, anchor, {{side.x() * size.x(), 0.0}, {0.0, side.y() * size.y()},
            side.cwiseProduct(size)});
    else
    {
        const Eigen::Vector2d along(part.x == 0 ? 0.5 : 0.0, part.y == 0 ? 0.5 : 0.0);
        const Eigen::Vector2d half = along.cwiseProduct(size), across = side.cwiseProduct(size);
        if (ratio)
            size *= shareInside(photo, anchor, {half, -half, across + half, across - half});
        else
        {
            const double share = std::min(shareInside(photo, anchor + half, across),
                shareInside(photo, anchor - half, across));
            size = size.cwiseProduct(Eigen::Vector2d(part.x == 0 ? 1.0 : share, part.y == 0 ? 1.0 : share));
        }
    }
    size = rounded(size, ratio);
    return {anchor + (side - Eigen::Vector2d::Ones()).cwiseProduct(size) / 2.0, size};
}

Frame largestFrame(const color::Geometry & geometry, double ratio)
{
    const Eigen::Vector2d image = geometry.imageSize().cast<double>();
    const double width = std::min(image.x(), image.y() * ratio);
    const Eigen::Vector2d size = rounded({width, width / ratio}, ratio);
    if ((image - size).cwiseAbs().maxCoeff() <= SAME_SIZE)
        return {{0.0, 0.0}, image};
    return {(image - size) / 2.0, size};
}

color::Crop cropOf(const color::Geometry & geometry, const Frame & frame)
{
    const Eigen::Vector2d image = geometry.imageSize().cast<double>();
    const Eigen::Vector2f corner = frame.corner.cwiseQuotient(image).cast<float>();
    const Eigen::Vector2f size = frame.size.cwiseQuotient(image).cast<float>();
    const color::Crop crop = geometry.cropTo({corner.x(), corner.y(), size.x(), size.y()});
    const bool is_whole = std::abs(crop.x) < ROUNDING && std::abs(crop.y) < ROUNDING && crop.width > 1.0f - ROUNDING &&
        crop.height > 1.0f - ROUNDING;
    return is_whole ? color::Crop() : crop;
}
}
