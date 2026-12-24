#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <Eigen/Dense>
#include <model/error.h>
#include <model/image.h>
#include <model/photo.h>
#include "plane.h"

namespace lookfit
{
/// The picture of the camera in the size in which it is compared.
struct PicturePlanes
{
    std::array<Plane, 3> linear; /// sRGB, negative outside of its colours
    Plane texture; /// contrast within a few pixels, of display values
};

/// At most 1600 pixels wide, with even sides.
model::Size comparedSize(model::Size preview);
PicturePlanes readPicture(const model::Image & preview, model::PreviewColours colours);

struct RawPlanes
{
    std::array<Plane, 3> colours; /// linear camera RGB in the light of the photo, grey has three equal values
    Plane clipped; /// share of each pixel that is at the white level
};

/// Without demosaicing, from cells of 2 x 2 samples.
model::Result<RawPlanes> readRaw(const model::SensorInfo & sensor, std::span<const std::byte> samples,
    const Eigen::Vector3f & neutral, model::Size target);
}
