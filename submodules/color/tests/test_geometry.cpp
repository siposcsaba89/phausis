#include "test_support.h"
#include <color/geometry.h>

using color::Geometry;
using color::Orientation;

namespace
{
const Eigen::Vector2i SENSOR(6000, 4000);

Geometry geometry(int exif)
{
    return {SENSOR, Orientation(exif)};
}
}

TEST(Geometry, FirstSensorPixelFollowsTheExifDefinition)
{
    const Eigen::Vector2f expected[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int exif = 1; exif <= 8; ++exif)
        expectNear(geometry(exif).sensorToImage({0.0f, 0.0f}), expected[exif - 1], 0.0f);
}

TEST(Geometry, FirstSensorRowFollowsTheExifDefinition)
{
    const Eigen::Vector2f end_of_row[] = {{1, 0}, {0, 0}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int exif = 1; exif <= 8; ++exif)
        expectNear(geometry(exif).sensorToImage({1.0f, 0.0f}), end_of_row[exif - 1], 0.0f);
}

TEST(Geometry, RoundTrip)
{
    const Eigen::Vector2f position(0.2f, 0.7f);
    for (int exif = 1; exif <= 8; ++exif)
    {
        expectNear(geometry(exif).imageToSensor(geometry(exif).sensorToImage(position)), position, 1e-6f);
        expectNear(geometry(exif).sensorToImage(geometry(exif).imageToSensor(position)), position, 1e-6f);
    }
}

TEST(Geometry, SizeIsSwappedForQuarterTurns)
{
    const Eigen::Vector2i turned(4000, 6000);
    for (int exif = 1; exif <= 8; ++exif)
        EXPECT_EQ(geometry(exif).imageSize(), exif < 5 ? SENSOR : turned);
}
