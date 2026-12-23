#pragma once

#include <cstdint>
#include <Eigen/Dense>

namespace color
{
/// Values of the EXIF orientation tag. The rotations are clockwise.
enum class Orientation : int32_t
{
    Normal = 1,
    MirrorHorizontal = 2,
    Rotate180 = 3,
    MirrorVertical = 4,
    Transpose = 5,
    Rotate90 = 6,
    Transverse = 7,
    Rotate270 = 8
};

/// Converts between the active area of the sensor and the upright image. Positions are 0 to 1 of either.
struct Geometry
{
    Orientation orientation = Orientation::Normal;

    Eigen::Vector2f sensorToImage(const Eigen::Vector2f & position) const;
    Eigen::Vector2f imageToSensor(const Eigen::Vector2f & position) const;
    Eigen::Vector2i imageSize(const Eigen::Vector2i & sensor_size) const;

    bool operator==(const Geometry &) const = default;
};
}
