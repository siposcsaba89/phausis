#include "test_support.h"
#include <color/curve.h>

namespace
{
color::TableF table(const std::vector<Eigen::Vector2f> & points)
{
    color::TableF result;
    color::calculateLookUpTable(points, result);
    return result;
}
}

TEST(Curve, StraightLineStaysStraight)
{
    const color::TableF lut = table({{0.0f, 0.0f}, {1.0f, 1.0f}});
    ASSERT_EQ(lut.width, 1025);
    ASSERT_EQ(lut.table_data.size(), 1025u);
    for (int i = 0; i < lut.width; ++i)
        ASSERT_NEAR(lut.table_data[i], i / 1024.0f, 1e-6f);
}

TEST(Curve, NaturalSplineCalculatedByHand)
{
    const color::TableF lut = table({{0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f}});
    EXPECT_NEAR(lut.table_data[256], 0.6875f, 1e-5f);
    EXPECT_NEAR(lut.table_data[512], 1.0f, 1e-6f);
    EXPECT_NEAR(lut.table_data[768], 0.6875f, 1e-5f);
}

TEST(Curve, PointOrderDoesNotMatter)
{
    const color::TableF sorted = table({{0.0f, 0.0f}, {0.25f, 0.15f}, {0.7f, 0.85f}, {1.0f, 1.0f}});
    const color::TableF mixed = table({{0.7f, 0.85f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {0.25f, 0.15f}});
    EXPECT_EQ(sorted.table_data, mixed.table_data);
    EXPECT_NEAR(sorted.table_data[256], 0.15f, 1e-6f);
}

TEST(Curve, FlatOutsideTheEndPoints)
{
    const color::TableF lut = table({{0.25f, 0.1f}, {0.75f, 0.9f}});
    EXPECT_FLOAT_EQ(lut.table_data[0], 0.1f);
    EXPECT_FLOAT_EQ(lut.table_data[1024], 0.9f);
}

TEST(Curve, WidthDoesNotMoveTheCurve)
{
    const std::vector<Eigen::Vector2f> points = {{0.0f, 0.0f}, {0.25f, 0.15f}, {0.7f, 0.85f}, {1.0f, 1.0f}};
    const color::TableF usual = table(points);
    color::TableF narrow;
    color::calculateLookUpTable(points, narrow, color::LUT_CURVE_TYPE_SPLINE, 257);
    ASSERT_EQ(narrow.table_data.size(), 257u);
    for (int i = 0; i < 257; ++i)
        ASSERT_EQ(narrow.table_data[i], usual.table_data[i * 4]);
}

TEST(Curve, DefaultToneTable)
{
    const size_t count = color::getDefaultToneTableSize() / sizeof(float);
    const float * values = color::getDefaultToneTableData();
    ASSERT_EQ(count, 1025u);
    EXPECT_FLOAT_EQ(values[0], 0.0f);
    EXPECT_FLOAT_EQ(values[1024], 1.0f);
    for (size_t i = 1; i < count; ++i)
        ASSERT_GT(values[i], values[i - 1]);
}

TEST(Curve, ToneCurveComparesPoints)
{
    const color::ToneCurve a{{{0.0f, 0.0f}, {1.0f, 1.0f}}}, b{{{0.0f, 0.0f}, {1.0f, 0.9f}}};
    EXPECT_EQ(a, a);
    EXPECT_NE(a, b);
    EXPECT_NE(a, color::ToneCurve());
}
