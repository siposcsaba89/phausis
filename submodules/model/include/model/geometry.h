#pragma once

#include <color/geometry.h>
#include "model/edit.h"
#include "model/photo.h"

namespace model
{
/// The only place that decides how the image lies on the sensor. Crop, angle and turns of the edit belong here too.
inline color::Geometry geometryOf(const PhotoInfo & info, const EditState &)
{
    const color::Rect2i & area = info.sensor.linearization.active_area;
    return {{area.w, area.h}, info.orientation};
}
}
