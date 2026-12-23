#pragma once

#include <array>
#include <optional>
#include <span>
#include <Eigen/Dense>

namespace color
{
/// By how much a distance from the optical centre is scaled. The distance 1 is a number of pixels that comes with it.
struct RadialScale
{
    std::array<double, 7> coefficients{1.0}; /// of the distance to the power of 0, 1, 2, ...

    double at(double distance) const;

    bool operator==(const RadialScale &) const = default;
};

/// The polynomial closest to the scales, which are at even steps from distance 0 to 1.
RadialScale fitRadialScale(std::span<const double> scales);

/// Where a straight picture is on the sensor. Both sides use the same pixels, the scale is of the straight picture.
struct Distortion
{
    Eigen::Vector2d centre{0.5, 0.5}; /// 0 to 1 of the active area of the sensor
    double unit = 1.0; /// the distance 1, in pixels of the sensor
    RadialScale scale;

    Eigen::Vector2d toSensor(const Eigen::Vector2d & straight, const Eigen::Vector2d & sensor_size) const;
    Eigen::Vector2d toStraight(const Eigen::Vector2d & sensor, const Eigen::Vector2d & sensor_size) const;

    bool operator==(const Distortion &) const = default;
};

/// Makes the straight picture larger or smaller, so that it just fills the frame of the sensor. Nothing when the data
/// cannot be used, because it folds the picture or needs a very large change.
std::optional<Distortion> fillFrame(const Distortion & distortion, const Eigen::Vector2i & sensor_size);

/// Where the lens puts red and blue, compared with green. Both start from the place of green on the sensor.
struct Fringes
{
    Eigen::Vector2d centre{0.5, 0.5}; /// 0 to 1 of the active area of the sensor
    double unit = 1.0; /// the distance 1, in pixels of the sensor
    RadialScale red;
    RadialScale blue;
    Eigen::Vector2d red_offset{0.0, 0.0}; /// in pixels of the sensor, of a lens whose parts are not exactly in line
    Eigen::Vector2d blue_offset{0.0, 0.0};

    bool operator==(const Fringes &) const = default;
};

/// How much light the lens leaves towards the corners.
struct Vignetting
{
    Eigen::Vector2d centre{0.5, 0.5}; /// 0 to 1 of the active area of the sensor
    double unit = 1.0; /// the distance 1, in pixels of the sensor
    RadialScale light; /// 1 where nothing is lost

    /// Whether the light is a plausible share of the full one everywhere on the sensor.
    bool isUsable(const Eigen::Vector2i & sensor_size) const;

    bool operator==(const Vignetting &) const = default;
};
}
