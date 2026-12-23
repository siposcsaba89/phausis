#pragma once

#include <memory>
#include <optional>
#include <string_view>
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

/// Counts what goes into the tone curve, from an 8-bit RGB picture rendered withoutCurve().
model::RenderStatistics countCurveInputs(const model::Image & picture);
}
