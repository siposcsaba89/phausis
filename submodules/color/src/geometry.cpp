#include "color/geometry.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace color
{
namespace
{
const double SIZE_ROUNDING = 0.01; /// in pixels, for shares that are not exact as float

/// The middle of the image on the sensor and the directions of its sides, in pixels.
struct Frame
{
    Eigen::Matrix2d turned = Eigen::Matrix2d::Identity(); /// without the angle
    Eigen::Matrix2d image_to_sensor = Eigen::Matrix2d::Identity();
    Eigen::Vector2d centre{0.0, 0.0};
    Eigen::Vector2d size{0.0, 0.0};
};

Eigen::Matrix2d rows(double a, double b, double c, double d)
{
    Eigen::Matrix2d matrix;
    matrix << a, b, c, d;
    return matrix;
}

Eigen::Matrix2d imageToSensor(Orientation orientation)
{
    switch (orientation)
    {
    case Orientation::Normal: break;
    case Orientation::MirrorHorizontal: return rows(-1, 0, 0, 1);
    case Orientation::Rotate180: return rows(-1, 0, 0, -1);
    case Orientation::MirrorVertical: return rows(1, 0, 0, -1);
    case Orientation::Transpose: return rows(0, 1, 1, 0);
    case Orientation::Rotate90: return rows(0, 1, -1, 0);
    case Orientation::Transverse: return rows(0, -1, -1, 0);
    case Orientation::Rotate270: return rows(0, -1, 1, 0);
    }
    return rows(1, 0, 0, 1);
}

Eigen::Vector2d centreOf(const Crop & crop)
{
    return {double(crop.x) + crop.width / 2.0, double(crop.y) + crop.height / 2.0};
}

Eigen::Vector2d sidesOf(const Crop & crop)
{
    return {crop.width, crop.height};
}

Frame frameOf(const Geometry & geometry)
{
    const Framing & framing = geometry.framing;
    Frame frame;
    frame.turned = imageToSensor(geometry.orientation);
    for (int32_t turn = 0; turn < framing.turn; turn += 90)
        frame.turned *= imageToSensor(Orientation::Rotate90);
    if (geometry.sensor_size.minCoeff() < 1)
        return frame;

    const double angle = framing.angle * std::numbers::pi / 180.0;
    frame.image_to_sensor = frame.turned * rows(std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle));
    const Eigen::Vector2d sensor = geometry.sensor_size.cast<double>();
    const Eigen::Vector2d nearest = (sensor / 2.0).cwiseMin(1.0); // of a crop of one pixel, for a centre on the border
    frame.centre = centreOf(framing.crop).cwiseProduct(sensor).cwiseMax(nearest).cwiseMin(sensor - nearest);
    const Eigen::Vector2d wanted = frame.turned.cwiseAbs().transpose() * sidesOf(framing.crop).cwiseProduct(sensor);
    const Eigen::Vector2d reach = frame.image_to_sensor.cwiseAbs() * wanted / 2.0;
    const Eigen::Vector2d room = frame.centre.cwiseMin(sensor - frame.centre);
    const double scale = std::min(1.0, room.cwiseQuotient(reach).minCoeff());
    frame.size = (wanted * scale).array() + SIZE_ROUNDING;
    frame.size = frame.size.array().floor().max(1.0);

    if (framing.angle == 0.0f) // whole pixels, so that an image in full size is not interpolated
    {
        const Eigen::Vector2d sides = frame.turned.cwiseAbs() * frame.size;
        const Eigen::Vector2d corner = (frame.centre - sides / 2.0).array().round();
        frame.centre = corner.cwiseMin(sensor - sides).cwiseMax(0.0) + sides / 2.0;
    }
    return frame;
}

}

bool isUsable(const Crop & crop)
{
    const Eigen::Vector2d centre = centreOf(crop), sides = sidesOf(crop);
    return centre.allFinite() && sides.allFinite() && centre.minCoeff() >= 0.0 && centre.maxCoeff() <= 1.0 &&
        sides.minCoeff() >= Crop::MIN_SIDE && sides.maxCoeff() <= 1.0;
}

bool isUsable(const Framing & framing)
{
    return isUsable(framing.crop) && std::isfinite(framing.angle) && framing.turn >= 0 && framing.turn < 360 &&
        framing.turn % 90 == 0;
}

Eigen::Vector2i Geometry::imageSize() const
{
    return frameOf(*this).size.cast<int>();
}

Eigen::Affine2d Geometry::imagePixelsToSensor() const
{
    const Frame frame = frameOf(*this);
    Eigen::Affine2d result = Eigen::Affine2d::Identity();
    result.linear() = frame.image_to_sensor;
    result.translation() = frame.centre - frame.image_to_sensor * frame.size / 2.0;
    return result;
}

Eigen::Vector2f Geometry::sensorToImage(const Eigen::Vector2f & position) const
{
    const Eigen::Vector2d sensor = sensor_size.cast<double>();
    Eigen::Vector2d place = position.cast<double>().cwiseProduct(sensor);
    if (distortion)
        place = distortion->toStraight(place, sensor);
    return (imagePixelsToSensor().inverse() * place).cwiseQuotient(imageSize().cast<double>()).cast<float>();
}

Eigen::Vector2f Geometry::imageToSensor(const Eigen::Vector2f & position) const
{
    const Eigen::Vector2d sensor = sensor_size.cast<double>();
    Eigen::Vector2d place = imagePixelsToSensor() * position.cast<double>().cwiseProduct(imageSize().cast<double>());
    if (distortion)
        place = distortion->toSensor(place, sensor);
    return place.cwiseQuotient(sensor).cast<float>();
}

Crop Geometry::cropTo(const Crop & part) const
{
    const Frame frame = frameOf(*this);
    if (frame.size.minCoeff() < 1.0)
        return framing.crop;
    const Eigen::Vector2d sensor = sensor_size.cast<double>();
    const Eigen::Vector2d centre =
        (imagePixelsToSensor() * centreOf(part).cwiseProduct(frame.size)).cwiseQuotient(sensor);
    const Eigen::Vector2d sides = (frame.turned.cwiseAbs() * sidesOf(part).cwiseProduct(frame.size)).cwiseQuotient(sensor)
        .cwiseMin(1.0);
    const Eigen::Vector2f corner = (centre - sides / 2.0).cast<float>();
    return {corner.x(), corner.y(), float(sides.x()), float(sides.y())};
}
}
