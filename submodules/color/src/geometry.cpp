#include "color/geometry.h"

namespace color
{
namespace
{
Orientation inverse(Orientation orientation)
{
    switch (orientation)
    {
    case Orientation::Rotate90: return Orientation::Rotate270;
    case Orientation::Rotate270: return Orientation::Rotate90;
    default: return orientation;
    }
}

Eigen::Vector2f apply(Orientation orientation, const Eigen::Vector2f & p)
{
    const float x = p.x(), y = p.y();
    switch (orientation)
    {
    case Orientation::Normal: return {x, y};
    case Orientation::MirrorHorizontal: return {1.0f - x, y};
    case Orientation::Rotate180: return {1.0f - x, 1.0f - y};
    case Orientation::MirrorVertical: return {x, 1.0f - y};
    case Orientation::Transpose: return {y, x};
    case Orientation::Rotate90: return {1.0f - y, x};
    case Orientation::Transverse: return {1.0f - y, 1.0f - x};
    case Orientation::Rotate270: return {y, 1.0f - x};
    }
    return p;
}
}

Eigen::Vector2f Geometry::sensorToImage(const Eigen::Vector2f & position) const
{
    return apply(orientation, position);
}

Eigen::Vector2f Geometry::imageToSensor(const Eigen::Vector2f & position) const
{
    return apply(inverse(orientation), position);
}

Eigen::Vector2i Geometry::imageSize(const Eigen::Vector2i & sensor_size) const
{
    switch (orientation)
    {
    case Orientation::Transpose:
    case Orientation::Rotate90:
    case Orientation::Transverse:
    case Orientation::Rotate270: return {sensor_size.y(), sensor_size.x()};
    default: return sensor_size;
    }
}
}
