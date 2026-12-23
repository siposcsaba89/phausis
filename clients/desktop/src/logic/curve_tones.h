#pragma once

#include <memory>
#include <color/profile.h>
#include <model/render.h>

namespace desktop
{
/// The same edit with a curve that changes nothing.
std::shared_ptr<const model::EditState> withoutCurve(const model::EditState & state);

/// Counts what goes into the tone curve, from an 8-bit RGB picture rendered withoutCurve(). With a camera look the
/// curve gets the finished values, otherwise the linear light before the last conversion.
model::RenderStatistics countCurveInputs(const model::Image & picture, const color::CameraProfile & profile,
    const color::ColorTemperature & white_balance);
}
