#pragma once

#include <cstddef>
#include <optional>
#include <vector>
#include <Eigen/Dense>
#include <color/curve.h>

namespace desktop
{
using CurvePoints = std::vector<Eigen::Vector2f>;

/// The pointer over the drawing of the curve. The position is 0 to 1 from the lower left corner, and outside of that
/// beside the drawing. The size of the drawing is in dp.
struct CurvePointer
{
    Eigen::Vector2f position{0.0f, 0.0f};
    Eigen::Vector2f size{1.0f, 1.0f};
};

/// The same values the renderer uses. Without a camera look, an empty curve is the standard one and not a straight line.
std::vector<float> curveLine(const color::ToneCurve & curve, bool has_look);
float valueOf(const std::vector<float> & line, float x);

/// The points to drag. For an empty curve they are on its line, so moving one of them leaves the rest where it is.
CurvePoints handlesOf(const color::ToneCurve & curve, bool has_look);
/// The points of an unchanged empty curve give an empty curve again.
color::ToneCurve curveOf(CurvePoints points, bool has_look);

/// The nearest point within reach.
std::optional<size_t> findPoint(const CurvePoints & points, const CurvePointer & pointer);
/// Returns the index, or nothing when there is no room between two points.
std::optional<size_t> addPoint(CurvePoints & points, Eigen::Vector2f position);
/// The place nearest to the wanted one where the point stays between its neighbours.
Eigen::Vector2f limitPoint(const CurvePoints & points, size_t index, Eigen::Vector2f wanted);
/// The first and the last point always stay.
bool canRemove(const CurvePoints & points, size_t index);
/// So far beside the drawing that a dragged point is removed.
bool isDraggedOut(const CurvePointer & pointer);
}
