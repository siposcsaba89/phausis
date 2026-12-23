#pragma once

#include <memory>
#include <optional>
#include <string_view>
#include <color/profile.h>
#include <model/render.h>

namespace desktop
{
/// What the drawing of the curve shows behind it. This belongs to the window and not to the edit.
enum class CurveBackground
{
    Off,
    Before, /// the tones that go into the curve
    BeforeAndAfter
};

std::string_view nameOf(CurveBackground background);
std::optional<CurveBackground> findCurveBackground(std::string_view name);
bool showsBefore(CurveBackground background);
bool showsAfter(CurveBackground background);

/// The same edit with a curve that changes nothing.
std::shared_ptr<const model::EditState> withoutCurve(const model::EditState & state);

/// Counts what goes into the tone curve, from an 8-bit RGB picture rendered withoutCurve(). With a camera look the
/// curve gets the finished values, otherwise the linear light before the last conversion.
model::RenderStatistics countCurveInputs(const model::Image & picture, const color::CameraProfile & profile,
    const color::ColorTemperature & white_balance);
/// Moves the histogram of the finished picture to the scale of the curve. Without a camera look it is only close,
/// because the conversion of the colours is left out.
model::RenderStatistics onCurveScale(const model::RenderStatistics & finished, bool has_look);
}
