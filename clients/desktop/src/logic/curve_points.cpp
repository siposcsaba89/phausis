#include "logic/curve_points.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace desktop
{
namespace
{
constexpr float OUTSIDE = 28.0f;
constexpr float GAP = 0.01f; /// so that two points can still be told apart
}

std::vector<float> curveLine(const color::ToneCurve & curve)
{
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

CurvePoints handlesOf(const color::ToneCurve & curve)
{
    return curve.points.empty() ? CurvePoints{{0.0f, 0.0f}, {1.0f, 1.0f}} : curve.points;
}

color::ToneCurve curveOf(CurvePoints points)
{
    if (points == handlesOf({}))
        return {};
    return {std::move(points)};
}

std::optional<size_t> findPoint(const CurvePoints & points, const CurvePointer & pointer)
{
    std::optional<size_t> nearest;
    float distance = pointer.reach;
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

std::optional<Eigen::Vector2f> findOnLine(const std::vector<float> & line, const CurvePointer & pointer)
{
    std::optional<Eigen::Vector2f> nearest;
    float distance = pointer.line_reach;
    const int steps = int(std::ceil(pointer.size.x()));
    for (int i = 0; i <= steps; ++i)
    {
        const float x = float(i) / float(steps);
        const Eigen::Vector2f place(x, valueOf(line, x));
        const float d = (place - pointer.position).cwiseProduct(pointer.size).norm();
        if (d < distance)
        {
            nearest = place;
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
