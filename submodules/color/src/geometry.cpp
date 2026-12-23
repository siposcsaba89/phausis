#include "color/geometry.h"

namespace color
{
namespace
{
Eigen::Vector2f convert(const Eigen::Affine2d & pixels, const Eigen::Vector2i & from, const Eigen::Vector2i & to,
    const Eigen::Vector2f & position)
{
    const Eigen::Vector2d result = pixels * position.cast<double>().cwiseProduct(from.cast<double>());
    return result.cwiseQuotient(to.cast<double>()).cast<float>();
}
}

Eigen::Vector2i Geometry::imageSize() const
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

Eigen::Affine2d Geometry::imagePixelsToSensor() const
{
    const double width = sensor_size.x(), height = sensor_size.y();
    Eigen::Affine2d result = Eigen::Affine2d::Identity();
    auto rows = result.affine();
    switch (orientation)
    {
    case Orientation::Normal: break;
    case Orientation::MirrorHorizontal: rows << -1, 0, width, 0, 1, 0; break;
    case Orientation::Rotate180: rows << -1, 0, width, 0, -1, height; break;
    case Orientation::MirrorVertical: rows << 1, 0, 0, 0, -1, height; break;
    case Orientation::Transpose: rows << 0, 1, 0, 1, 0, 0; break;
    case Orientation::Rotate90: rows << 0, 1, 0, -1, 0, height; break;
    case Orientation::Transverse: rows << 0, -1, width, -1, 0, height; break;
    case Orientation::Rotate270: rows << 0, -1, width, 1, 0, 0; break;
    }
    return result;
}

Eigen::Vector2f Geometry::sensorToImage(const Eigen::Vector2f & position) const
{
    return convert(imagePixelsToSensor().inverse(), sensor_size, imageSize(), position);
}

Eigen::Vector2f Geometry::imageToSensor(const Eigen::Vector2f & position) const
{
    return convert(imagePixelsToSensor(), imageSize(), sensor_size, position);
}
}
