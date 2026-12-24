#pragma once

#include <atomic>
#include <optional>
#include <Eigen/Dense>
#include "plane.h"

namespace lookfit
{
/// Where a place of the camera picture is in the turned raw photo. Both have the same size.
struct Alignment
{
    using Correction = Eigen::Matrix<double, 8, 1>;

    model::Size size;
    double scale = 1.0;
    Eigen::Vector2d shift = Eigen::Vector2d::Zero(); /// pixels
    Correction correction = Correction::Zero(); /// lens distortion and small errors, see basis()

    /// For x or y: constant, x, y, radius^2 and radius^4 of the correction, in units of half the width.
    static Eigen::Matrix<double, 2, 8> basis(model::Size size, const Eigen::Vector2d & at);
    Eigen::Vector2d operator()(const Eigen::Vector2d & at) const;
};

struct RoughMatch
{
    Alignment alignment;
    int quarter_turns = 0; /// counterclockwise, of the raw photo
    double correlation = 0.0;
};

/// Tries turns, sizes and shifts on small pictures. Both luminances are linear and not negative. Turned, the raw photo has
/// the size of the picture.
RoughMatch matchRoughly(const Plane & picture, const Plane & raw);

struct FineMatch
{
    Alignment alignment;
    std::optional<double> residual; /// median shift that is left, in pixels. Empty when the picture has no structure.
};

/// Measures the shift in many small blocks. Both luminances are linear, and the raw photo is turned.
FineMatch matchFinely(const Plane & picture, const Plane & raw, const Alignment & rough, const std::atomic<bool> & stop);
}
