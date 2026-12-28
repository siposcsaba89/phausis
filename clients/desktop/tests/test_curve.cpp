#include <gtest/gtest.h>
#include <core/edit_rules.h>
#include <logic/curve_points.h>
#include <logic/curve_tones.h>

using namespace desktop;

namespace
{
constexpr float SIDE = 200.0f;

CurvePointer at(float x, float y)
{
    return {{x, y}, {SIDE, SIDE}};
}

bool isAccepted(const CurvePoints & points)
{
    const auto checked = core::checkCurve({points});
    return checked && checked->points == points;
}
}

TEST(CurvePoints, ThePointerFindsTheNearestPointWithinReach)
{
    const CurvePoints points{{0.0f, 0.0f}, {0.5f, 0.5f}, {0.55f, 0.5f}, {1.0f, 1.0f}};
    EXPECT_EQ(findPoint(points, at(0.52f, 0.5f)), 1u);
    EXPECT_EQ(findPoint(points, at(0.53f, 0.5f)), 2u);
    EXPECT_EQ(findPoint(points, at(1.03f, 1.03f)), 3u);
    EXPECT_FALSE(findPoint(points, at(0.5f, 0.4f)));
}

TEST(CurvePoints, APointNeverPassesItsNeighbours)
{
    CurvePoints points{{0.0f, 0.0f}, {0.3f, 0.2f}, {0.6f, 0.8f}, {1.0f, 1.0f}};
    for (size_t index = 0; index < points.size(); ++index)
        for (const float x : {-2.0f, 0.0f, 0.3f, 0.45f, 0.6f, 1.0f, 3.0f})
        {
            CurvePoints moved = points;
            moved[index] = limitPoint(points, index, {x, x});
            EXPECT_TRUE(isAccepted(moved)) << index << " to " << x;
        }
    points[2].x() = 0.301f;
    EXPECT_EQ(limitPoint(points, 1, points[1]), points[1]);
    EXPECT_EQ(limitPoint(points, 2, {0.0f, 0.8f}), points[2]);
}

TEST(CurvePoints, AFingerFindsTheNearestPlaceOnTheLine)
{
    CurvePointer pointer = at(0.6f, 0.4f);
    EXPECT_FALSE(findOnLine(curveLine({}), pointer));
    pointer.line_reach = 30.0f;
    const auto place = findOnLine(curveLine({}), pointer);
    ASSERT_TRUE(place);
    EXPECT_NEAR(place->x(), 0.5f, 0.01f);
    EXPECT_NEAR(place->y(), 0.5f, 0.01f);
    pointer.position = {0.7f, 0.4f};
    EXPECT_FALSE(findOnLine(curveLine({}), pointer));
}

TEST(CurvePoints, AClickAddsAPointInOrder)
{
    for (const float x : {0.0f, 0.001f, 0.3f, 0.5f, 0.999f, 1.0f})
    {
        CurvePoints points{{0.0f, 0.0f}, {0.5f, 0.2f}, {1.0f, 1.0f}};
        const auto index = addPoint(points, {x, 0.9f});
        ASSERT_TRUE(index) << x;
        EXPECT_EQ(points.size(), 4u);
        EXPECT_TRUE(canRemove(points, *index)) << x;
        EXPECT_TRUE(isAccepted(points)) << x;
    }
    CurvePoints short_curve{{0.4f, 0.0f}, {0.6f, 1.0f}};
    EXPECT_EQ(addPoint(short_curve, {0.1f, 0.0f}), 0u);
    CurvePoints full{{0.5f, 0.0f}, {0.515f, 1.0f}};
    EXPECT_FALSE(addPoint(full, {0.51f, 0.5f}));
    EXPECT_EQ(full.size(), 2u);
}
