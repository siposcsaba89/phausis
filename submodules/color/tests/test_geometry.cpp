#include "test_support.h"
#include <color/geometry.h>

using color::Crop;
using color::Geometry;
using color::Orientation;

namespace
{
const Eigen::Vector2i SENSOR(6000, 4000);

Geometry geometry(int exif)
{
    return {SENSOR, Orientation(exif)};
}

/// How far the corners of the image are outside the photo, in pixels.
float outside(const Geometry & geometry)
{
    float result = 0.0f;
    for (const Eigen::Vector2f corner : {Eigen::Vector2f(0, 0), {1, 0}, {0, 1}, {1, 1}})
    {
        const Eigen::Array2f place = geometry.imageToSensor(corner).array();
        result = std::max(result, ((-place).max(place - 1.0f) * SENSOR.cast<float>().array()).maxCoeff());
    }
    return result;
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

TEST(Geometry, TurnsFollowTheOrientationOfTheCamera)
{
    Geometry portrait = geometry(6);
    const Eigen::Vector2f top_right(1.0f, 0.0f), on_sensor = portrait.imageToSensor(top_right);
    const Eigen::Vector2f after_turns[] = {{1, 0}, {1, 1}, {0, 1}, {0, 0}};
    for (int32_t i = 0; i < 4; ++i)
    {
        portrait.framing.turn = i * 90;
        expectNear(portrait.sensorToImage(on_sensor), after_turns[i], 0.0f);
        EXPECT_EQ(portrait.imageSize(), i % 2 ? SENSOR : Eigen::Vector2i(4000, 6000));
    }
}

TEST(Geometry, PositiveAngleTurnsThePictureClockwise)
{
    for (const int exif : {1, 2, 5, 6})
    {
        Geometry straight = geometry(exif), turned = straight;
        turned.framing.angle = 10.0f;
        const Eigen::Vector2f right_of_centre = turned.sensorToImage(straight.imageToSensor({0.6f, 0.5f}));
        EXPECT_GT(right_of_centre.x(), 0.55f) << exif;
        EXPECT_GT(right_of_centre.y(), 0.51f) << exif;
    }
}

TEST(Geometry, NothingOutsideThePhotoIsVisible)
{
    for (int exif = 1; exif <= 8; ++exif)
        for (const float angle : {-45.0f, -3.3f, 0.0f, 0.01f, 20.0f, 45.0f})
            for (const int32_t turn : {0, 90, 180, 270})
                for (const Crop crop : {Crop(), Crop{0.0f, 0.0f, 0.3f, 0.7f}, Crop{0.9f, 0.05f, 0.1f, 0.9f},
                         Crop{0.99f, 0.0f, 0.01f, 1.0f}, Crop{0.6f, 0.6f, 0.8f, 0.8f}, Crop{0.1f, 0.2f, 0.9f, 0.9f}, Crop{0.1234f, 0.4321f, 0.3333f, 0.1f}})
                {
                    const Geometry framed{SENSOR, Orientation(exif), {crop, angle, turn}};
                    EXPECT_LT(outside(framed), 0.02f) << exif << " " << angle << " " << turn << " " << crop.x;
                    EXPECT_GE(framed.imageSize().minCoeff(), 1);
                    const Eigen::Vector2f position(0.2f, 0.7f);
                    expectNear(framed.sensorToImage(framed.imageToSensor(position)), position, 1e-3f);
                }
}

TEST(Geometry, StraighteningKeepsTheProportionsAndTheStoredCrop)
{
    Geometry framed = geometry(1);
    framed.framing = {{0.1f, 0.2f, 0.8f, 0.8f}, 0.0f, 0};
    EXPECT_EQ(framed.imageSize(), Eigen::Vector2i(4800, 3200));
    framed.framing.angle = 15.0f;
    const Eigen::Vector2i smaller = framed.imageSize();
    EXPECT_LT(smaller.x(), 4800);
    EXPECT_NEAR(double(smaller.x()) / smaller.y(), 1.5, 0.002);
    framed.framing.angle = 0.0f;
    EXPECT_EQ(framed.imageSize(), Eigen::Vector2i(4800, 3200));
}

TEST(Geometry, CropWithoutAngleStartsAtAWholePixel)
{
    for (int exif = 1; exif <= 8; ++exif)
    {
        const Geometry framed{SENSOR, Orientation(exif), {{0.12345f, 0.2345f, 0.33333f, 0.44444f}}};
        const Eigen::Vector2d start = framed.imagePixelsToSensor().translation();
        EXPECT_EQ(start, Eigen::Vector2d(start.array().round())) << exif;
    }
}

TEST(Geometry, CropToAPartShowsThisPart)
{
    for (int exif = 1; exif <= 8; ++exif)
        for (const float angle : {0.0f, -7.0f, 30.0f})
        {
            const Geometry before{SENSOR, Orientation(exif), {{0.1f, 0.1f, 0.8f, 0.7f}, angle, 90}};
            Geometry after = before;
            after.framing.crop = before.cropTo({0.5f, 0.25f, 0.25f, 0.5f});
            EXPECT_TRUE(color::isUsable(after.framing));
            expectNear(after.imageToSensor({0.0f, 0.0f}), before.imageToSensor({0.5f, 0.25f}), 4e-4f);
            expectNear(after.imageToSensor({1.0f, 1.0f}), before.imageToSensor({0.75f, 0.75f}), 4e-4f);
        }
}

TEST(Geometry, AStraightPictureJustFillsTheFrame)
{
    for (const double change : {-0.04, 0.03})
    {
        Geometry framed{SENSOR, Orientation::Rotate90, {{0.0f, 0.0f, 1.0f, 1.0f}}};
        framed.distortion = color::fillFrame({.centre = {0.51, 0.5}, .unit = 2000.0, .scale = {{1.0 - change, 0.0, change}}}, SENSOR);
        ASSERT_TRUE(framed.distortion);
        EXPECT_EQ(framed.imageSize(), Eigen::Vector2i(4000, 6000));
        float margin = 1.0f;
        for (int i = 0; i <= 100; ++i)
            for (const Eigen::Vector2f & place : {Eigen::Vector2f(i / 100.0f, 0.0f), Eigen::Vector2f(i / 100.0f, 1.0f),
                    Eigen::Vector2f(0.0f, i / 100.0f), Eigen::Vector2f(1.0f, i / 100.0f)})
            {
                const Eigen::Vector2f on_sensor = framed.imageToSensor(place);
                margin = std::min({margin, on_sensor.minCoeff(), 1.0f - on_sensor.maxCoeff()});
                expectNear(framed.sensorToImage(on_sensor), place, 1e-4f);
            }
        EXPECT_NEAR(margin, 0.0f, 1e-4f) << change;
    }
}

TEST(Geometry, DistortionThatFoldsThePictureIsNotUsed)
{
    EXPECT_FALSE(color::fillFrame({.unit = 2000.0, .scale = {{1.0, 0.0, -0.5}}}, SENSOR));
    EXPECT_FALSE(color::fillFrame({.unit = 2000.0, .scale = {{0.0}}}, SENSOR));
}
