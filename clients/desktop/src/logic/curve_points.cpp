#include "logic/curve_points.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace desktop
{
namespace
{
constexpr float REACH = 14.0f;
constexpr float OUTSIDE = 28.0f;
constexpr float GAP = 0.01f; /// so that two points can still be told apart
/// With these points the spline follows the standard curve within 5 of 255 steps, in the darkest shadows, and mostly
/// within one.
constexpr float STANDARD_POSITIONS[] = {0.0f, 0.03f, 0.08f, 0.2f, 0.45f, 0.7f, 1.0f};
}

std::vector<float> curveLine(const color::ToneCurve & curve, bool has_look)
{
    if (curve.points.empty() && !has_look)
    {
        const float * start = color::getDefaultToneTableData();
        return {start, start + color::getDefaultToneTableSize() / sizeof(float)};
    }
    if (curve.points.empty())
        return {0.0f, 1.0f};
    color::TableF table;
    color::calculateLookUpTable(curve.points, table);
    return std::move(table.table_data);
}

float valueOf(const std::vector<float> & line, float x)
{
    const float place = std::clamp(x, 0.0f, 1.0f) * float(line.size() - 1);
    const size_t left = std::min(size_t(place), line.size() - 2);
    return std::clamp(std::lerp(line[left], line[left + 1], place - float(left)), 0.0f, 1.0f);
}

CurvePoints handlesOf(const color::ToneCurve & curve, bool has_look)
{
    if (!curve.points.empty())
        return curve.points;
    if (has_look)
        return {{0.0f, 0.0f}, {1.0f, 1.0f}};
    const std::vector<float> line = curveLine(curve, has_look);
    CurvePoints points;
    for (const float x : STANDARD_POSITIONS)
        points.push_back({x, valueOf(line, x)});
    return points;
}

color::ToneCurve curveOf(CurvePoints points, bool has_look)
{
    if (points == handlesOf({}, has_look))
        return {};
    return {std::move(points)};
}

std::optional<size_t> findPoint(const CurvePoints & points, const CurvePointer & pointer)
{
    std::optional<size_t> nearest;
    float distance = REACH;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const float d = (points[i] - pointer.position).cwiseProduct(pointer.size).norm();
        if (d < distance)
        {
            nearest = i;
            distance = d;
        }
    }
    return nearest;
}

std::optional<size_t> addPoint(CurvePoints & points, Eigen::Vector2f position)
{
    auto after = std::ranges::upper_bound(points, position.x(), {}, [](const Eigen::Vector2f & p) { return p.x(); });
    if (after == points.begin() && points.front().x() < GAP)
        ++after;
    else if (after == points.end() && points.back().x() > 1.0f - GAP)
        --after;
    const float low = after == points.begin() ? 0.0f : std::prev(after)->x() + GAP;
    const float high = after == points.end() ? 1.0f : after->x() - GAP;
    if (low > high)
        return std::nullopt;
    const auto added = points.insert(after, {std::clamp(position.x(), low, high),
                                             std::clamp(position.y(), 0.0f, 1.0f)});
    return size_t(added - points.begin());
}

Eigen::Vector2f limitPoint(const CurvePoints & points, size_t index, Eigen::Vector2f wanted)
{
    // two points of an AI can be nearer to each other than the gap, and touching one must not move it
    const float x = points[index].x();
    const float low = index == 0 ? 0.0f : std::min(points[index - 1].x() + GAP, x);
    const float high = index + 1 == points.size() ? 1.0f : std::max(points[index + 1].x() - GAP, x);
    return {std::clamp(wanted.x(), low, high), std::clamp(wanted.y(), 0.0f, 1.0f)};
}

bool canRemove(const CurvePoints & points, size_t index)
{
    return index > 0 && index + 1 < points.size();
}

bool isDraggedOut(const CurvePointer & pointer)
{
    const Eigen::Vector2f inside = pointer.position.cwiseMax(0.0f).cwiseMin(1.0f);
    return (pointer.position - inside).cwiseProduct(pointer.size).cwiseAbs().maxCoeff() > OUTSIDE;
}
}
