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
    float reach = 14.0f; /// dp to a point
    float line_reach = 0.0f; /// dp to the line, for fingers
};

/// The same values the renderer uses.
std::vector<float> curveLine(const color::ToneCurve & curve);
float valueOf(const std::vector<float> & line, float x);

/// The points to drag. For an empty curve they are the ends of a straight line.
CurvePoints handlesOf(const color::ToneCurve & curve);
/// The ends of a straight line give an empty curve again.
color::ToneCurve curveOf(CurvePoints points);

/// The nearest point within reach.
std::optional<size_t> findPoint(const CurvePoints & points, const CurvePointer & pointer);
/// The nearest place on the line within line_reach.
std::optional<Eigen::Vector2f> findOnLine(const std::vector<float> & line, const CurvePointer & pointer);
/// Returns the index, or nothing when there is no room between two points.
std::optional<size_t> addPoint(CurvePoints & points, Eigen::Vector2f position);
/// The place nearest to the wanted one where the point stays between its neighbours.
Eigen::Vector2f limitPoint(const CurvePoints & points, size_t index, Eigen::Vector2f wanted);
/// The first and the last point always stay.
bool canRemove(const CurvePoints & points, size_t index);
/// So far beside the drawing that a dragged point is removed.
bool isDraggedOut(const CurvePointer & pointer);
}
