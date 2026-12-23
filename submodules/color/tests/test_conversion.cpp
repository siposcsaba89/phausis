#include "test_support.h"
#include <color/color_temperature.h>
#include <color/conversion.h>

namespace
{
const Eigen::Vector2f D65(0.3127f, 0.3290f);
const Eigen::Vector2f ILLUMINANT_A(0.44757f, 0.40745f);
}

TEST(Conversion, XyAndXyz)
{
    expectNear(color::xy2XYZ(D65), Eigen::Vector3f(0.95046f, 1.0f, 1.08906f), 1e-4f);
    expectNear(color::XYZ2xy(color::xy2XYZ(D65)), D65, 1e-6f);
    expectNear(color::XYZ2xy(Eigen::Vector3f(2.0f, 4.0f, 2.0f)), Eigen::Vector2f(0.25f, 0.5f), 1e-6f);
}

TEST(Conversion, HsvUsesHueFromZeroToSix)
{
    expectNear(color::rgb2hsv({1.0f, 0.0f, 0.0f}), Eigen::Vector3f(0.0f, 1.0f, 1.0f), 1e-6f);
    expectNear(color::rgb2hsv({0.0f, 0.5f, 0.0f}), Eigen::Vector3f(2.0f, 1.0f, 0.5f), 1e-6f);
    expectNear(color::rgb2hsv({0.0f, 0.0f, 1.0f}), Eigen::Vector3f(4.0f, 1.0f, 1.0f), 1e-6f);
    expectNear(color::rgb2hsv({0.3f, 0.3f, 0.3f}), Eigen::Vector3f(0.0f, 0.0f, 0.3f), 1e-6f);
}

TEST(Conversion, HsvRoundTrip)
{
    for (float r : {0.0f, 0.2f, 0.7f, 1.0f})
        for (float g : {0.0f, 0.3f, 0.7f, 1.0f})
            for (float b : {0.0f, 0.1f, 0.9f, 1.0f})
                expectNear(color::hsv2rgb(color::rgb2hsv({r, g, b})), Eigen::Vector3f(r, g, b), 1e-6f);
}

TEST(Conversion, BradfordMatchesPublishedD65ToD50)
{
    Eigen::Matrix3f expected;
    expected << 1.0478112f, 0.0228866f, -0.0501270f,
                0.0295424f, 0.9904844f, -0.0170491f,
                -0.0092345f, 0.0150436f, 0.7521316f;
    const Eigen::Vector3f d65(0.95047f, 1.0f, 1.08883f), d50(0.96422f, 1.0f, 0.82521f);
    const Eigen::Matrix3f m = color::BradfordCromaticAdaptationMatrix(d65, d50);
    expectNear(m, expected, 1e-4f);
    expectNear(m * d65, d50, 1e-5f);
}

TEST(Conversion, DaylightAndTungstenChromaticity)
{
    expectNear(color::CCT2xy(6500.0f), Eigen::Vector2f(0.3135f, 0.3237f), 5e-4f);
    expectNear(color::CCT2xy(2856.0f), ILLUMINANT_A, 5e-4f);
    EXPECT_NEAR(color::xy2CCT(D65), 6504.0f, 10.0f);
}

TEST(Conversion, InterpolationIsLinearInInverseTemperature)
{
    EXPECT_FLOAT_EQ(color::findLinearInterpolationCoefficient(3000.0f, 6000.0f, 2000.0f), 1.0f);
    EXPECT_NEAR(color::findLinearInterpolationCoefficient(3000.0f, 6000.0f, 4000.0f), 0.5f, 1e-5f);
    EXPECT_FLOAT_EQ(color::findLinearInterpolationCoefficient(3000.0f, 6000.0f, 7000.0f), 0.0f);
    EXPECT_FLOAT_EQ(color::findLinearInterpolationCoefficient(5000.0f, 5000.0f, 7000.0f), 1.0f);
    EXPECT_FLOAT_EQ(color::findLinearInterpolationCoefficient(0.0f, 6000.0f, 7000.0f), 1.0f);
}

TEST(ColorTemperature, StandardIlluminants)
{
    EXPECT_NEAR(color::ColorTemperature(D65).temperature(), 6504.0f, 15.0f);
    const color::ColorTemperature tungsten(ILLUMINANT_A);
    EXPECT_NEAR(tungsten.temperature(), 2856.0f, 10.0f);
    EXPECT_NEAR(tungsten.tint(), 0.0f, 1.0f);
}

TEST(ColorTemperature, RoundTripThroughXy)
{
    for (float temperature : {2000.0f, 2900.0f, 4200.0f, 5500.0f, 6504.0f, 9000.0f})
    {
        for (float tint : {-40.0f, 0.0f, 25.0f})
        {
            const color::ColorTemperature back(color::ColorTemperature(temperature, tint).xyWite());
            EXPECT_NEAR(back.temperature(), temperature, temperature * 0.002f);
            EXPECT_NEAR(back.tint(), tint, 0.3f);
        }
    }
}

TEST(ColorTemperature, PositiveTintDescribesGreenishLight)
{
    const Eigen::Vector2f neutral = color::ColorTemperature(5500.0f, 0.0f).xyWite();
    EXPECT_GT(color::ColorTemperature(5500.0f, 30.0f).xyWite().y(), neutral.y());
    EXPECT_LT(color::ColorTemperature(5500.0f, -30.0f).xyWite().y(), neutral.y());
}
