#pragma once

#include <cstdint>
#include <optional>
#include <Eigen/Dense>
#include "color/lens.h"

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

/// 0 to 1 of the active area of the sensor. The rectangle is turned around its own centre by the angle of the framing.
struct Crop
{
    static constexpr float MIN_SIDE = 0.01f;

    float x = 0.0f;
    float y = 0.0f;
    float width = 1.0f;
    float height = 1.0f;

    bool operator==(const Crop &) const = default;
};

/// What the user decided about the borders of the image.
struct Framing
{
    Crop crop;
    float angle = 0.0f; /// degrees by which the picture is turned clockwise
    int32_t turn = 0; /// 0, 90, 180 or 270 degrees clockwise, after the orientation of the camera

    bool operator==(const Framing &) const = default;
};

/// The centre must be on the photo. Parts outside are allowed, because Geometry makes the crop smaller.
bool isUsable(const Crop & crop);
bool isUsable(const Framing & framing);

/// Converts between the active area of the sensor and the finished image, which is upright, straightened and cropped.
/// Positions are 0 to 1 of either. A crop that reaches over the edge of the photo is made smaller around its centre and
/// keeps its proportions, so the image never shows anything outside the photo.
struct Geometry
{
    Eigen::Vector2i sensor_size{0, 0};
    Orientation orientation = Orientation::Normal;
    Framing framing = {};
    std::optional<Distortion> distortion = {}; /// see fillFrame. The crop is a part of the straight picture.

    Eigen::Vector2i imageSize() const;
    /// In pixels of both, from corner to corner: the middle of the first pixel is at 0.5. Without the distortion, so to
    /// the straight picture, which has the size of the sensor.
    Eigen::Affine2d imagePixelsToSensor() const;
    Eigen::Vector2f sensorToImage(const Eigen::Vector2f & position) const;
    Eigen::Vector2f imageToSensor(const Eigen::Vector2f & position) const;
    /// The crop that leaves this part of the image, 0 to 1 of it. Values outside make the image larger.
    Crop cropTo(const Crop & part) const;

    bool operator==(const Geometry &) const = default;
};
}
