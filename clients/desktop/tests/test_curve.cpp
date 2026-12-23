#include <gtest/gtest.h>
#include <core/edit_rules.h>
#include <logic/curve_points.h>
#include <logic/curve_tones.h>
#include "test_support.h"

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

TEST(CurvePoints, AnUntouchedCurveStaysEmpty)
{
    for (const bool has_look : {false, true})
    {
        const CurvePoints handles = handlesOf({}, has_look);
        EXPECT_TRUE(isAccepted(handles));
        EXPECT_TRUE(curveOf(handles, has_look).points.empty());
        const std::vector<float> own = curveLine({}, has_look);
        const std::vector<float> drawn = curveLine({handles}, has_look);
        for (float x = 0.0f; x <= 1.0f; x += 0.01f)
            EXPECT_NEAR(valueOf(own, x), valueOf(drawn, x), 0.006f) << x;
    }
}

TEST(CurvePoints, FarBesideTheDrawingIsOutside)
{
    EXPECT_FALSE(isDraggedOut(at(1.1f, -0.1f)));
    EXPECT_TRUE(isDraggedOut(at(0.5f, 1.2f)));
    EXPECT_TRUE(isDraggedOut(at(-0.2f, 0.5f)));
}

TEST(CurveTones, AreCountedWhereTheCurveGetsThem)
{
    const model::Image grey{{2, 1}, model::OutputFormat::Rgb8, std::vector<std::byte>(6, std::byte(188))};
    color::CameraProfile profile = cameraProfile();
    profile.look.reset();
    const color::ColorTemperature daylight(5500.0f, 0.0f);
    for (const auto & counts : countCurveInputs(grey, profile, daylight).histogram)
        EXPECT_EQ(counts[127] + counts[128] + counts[129], 2u);
    profile.look = std::make_shared<const color::CameraLook>();
    for (const auto & counts : countCurveInputs(grey, profile, daylight).histogram)
        EXPECT_EQ(counts[188], 2u);
}

TEST(CurveBackground, HasAPlainNameForEachChoice)
{
    for (const CurveBackground background : {CurveBackground::Off, CurveBackground::Before,
                                             CurveBackground::BeforeAndAfter})
        EXPECT_EQ(findCurveBackground(nameOf(background)), background);
    EXPECT_FALSE(findCurveBackground("after"));
    EXPECT_FALSE(showsBefore(CurveBackground::Off) || showsAfter(CurveBackground::Off));
    EXPECT_TRUE(showsBefore(CurveBackground::Before) && !showsAfter(CurveBackground::Before));
    EXPECT_TRUE(showsBefore(CurveBackground::BeforeAndAfter) && showsAfter(CurveBackground::BeforeAndAfter));
}
