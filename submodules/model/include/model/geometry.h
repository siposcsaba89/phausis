#pragma once

#include <color/geometry.h>
#include "model/edit.h"
#include "model/photo.h"

namespace model
{
/// The only place that decides how the image lies on the sensor.
inline color::Geometry geometryOf(const PhotoInfo & info, const EditState & state)
{
    const color::Rect2i & area = info.sensor.linearization.active_area;
    return {{area.w, area.h}, info.orientation, state.framing,
        state.lens.distortion ? info.lens.distortion : std::nullopt};
}
}
