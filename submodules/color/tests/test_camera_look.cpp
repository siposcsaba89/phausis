#include "test_support.h"
#include <cmath>
#include <color/conversion.h>

namespace
{
const Eigen::Vector3f WARM(0.8f, 1.0f, 0.4f);
const Eigen::Vector3f DAYLIGHT(0.5f, 1.0f, 0.7f);

color::CameraLookData lookData()
{
    color::CameraLookData data;
    data.camera_to_srgb = Eigen::Matrix3f::Identity();
    data.curve_x = {0.0f, 0.5f, 1.0f};
    data.curve_y = {0.0f, 0.8f, 1.0f};
    return data;
}

color::CameraLookData::ColourStage stage()
{
    return {{0.3f, 0.6f, 0.1f}, {1.0f, 0.1f, 0.2f, 0.9f},
            {0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f}, {1.0f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f}};
}

std::string errorOf(const color::CameraLookData & data, const color::CameraProfile & base = srgbCamera(WARM, DAYLIGHT))
{
    const auto profile = color::makeCameraLookProfile(data, base);
    return profile ? "" : profile.error();
}
}

TEST(CameraLook, ForwardMatrixMapsWhiteToD50)
{
    Eigen::Matrix3f camera_to_srgb;
    camera_to_srgb << 1.7f, -0.9f, 0.2f, -0.3f, 1.6f, -0.3f, -0.1f, -0.4f, 1.5f;
    expectNear(color::forwardMatrixFromSrgb(camera_to_srgb) * Eigen::Vector3f::Ones(),
               color::xy2XYZ(color::D50_white_xy), 1e-5f);
}

TEST(CameraLook, ColorMatrixMapsTheLightToTheNeutral)
{
    const Eigen::Matrix3f m = color::colorMatrixFromForward(
        color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity()), 4000.0f, WARM);
    expectNear(m * color::xy2XYZ(color::CCT2xy(4000.0f)), WARM, 1e-4f);
}

TEST(CameraLook, CurveIsSampledAtSquares)
{
    const auto profile = color::makeCameraLookProfile(lookData(), srgbCamera(WARM, DAYLIGHT));
    ASSERT_TRUE(profile) << profile.error();
    const std::vector<float> & curve = profile->look->curve;
    ASSERT_EQ(curve.size(), 1024u);
    const float x = std::pow(300 / 1023.0f, 2.0f);
    EXPECT_NEAR(curve[300], x * 1.6f, 1e-5f);
    EXPECT_FLOAT_EQ(curve.front(), 0.0f);
    EXPECT_FLOAT_EQ(curve.back(), 1.0f);
}

TEST(CameraLook, KeepsTheWhiteBalanceOfTheBaseProfile)
{
    color::CameraLookData data = lookData();
    data.camera_to_srgb << 1.7f, -0.9f, 0.2f, -0.3f, 1.6f, -0.3f, -0.1f, -0.4f, 1.5f;
    const color::CameraProfile base = srgbCamera(WARM, DAYLIGHT);
    const auto profile = color::makeCameraLookProfile(data, base);
    ASSERT_TRUE(profile) << profile.error();
    EXPECT_EQ(profile->calibration_temperatures, base.calibration_temperatures);
    for (size_t i = 0; i < 2; ++i)
    {
        const Eigen::Vector3f light = color::xy2XYZ(color::CCT2xy(base.calibration_temperatures[i]));
        expectNear(profile->T_ColorMatrices[i] * light, base.T_ColorMatrices[i] * light, 1e-4f);
    }
}

TEST(CameraLook, ColourStageAndName)
{
    color::CameraLookData data = lookData();
    data.colour_stage = stage();
    data.picture_style = "Neutral";
    data.provisional = true;
    const auto profile = color::makeCameraLookProfile(data, srgbCamera(WARM, DAYLIGHT));
    ASSERT_TRUE(profile) << profile.error();
    EXPECT_EQ(profile->name, "Camera look: Neutral (provisional)");
    const std::array<float, 19> expected{0.3f, 0.6f, 0.1f, 1.0f, 0.1f, 0.2f, 0.9f,
                                         0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f};
    EXPECT_EQ(profile->look->stage, expected);
}

TEST(CameraLook, WithoutColourStageNothingChangesColour)
{
    const auto profile = color::makeCameraLookProfile(lookData(), srgbCamera(WARM, DAYLIGHT));
    ASSERT_TRUE(profile) << profile.error();
    EXPECT_EQ(profile->name, "Camera look");
    EXPECT_EQ(profile->look->stage, color::CameraLook().stage);
    EXPECT_TRUE(profile->hue_sat_map.empty());
}

TEST(CameraLook, RejectsBadData)
{
    color::CameraLookData data = lookData();
    EXPECT_EQ(errorOf(data), "");
    data.camera_to_srgb.setZero();
    EXPECT_EQ(errorOf(data), "singular matrix");
    data = lookData();
    data.curve_x = {0.0f, 0.5f, 0.5f};
    EXPECT_EQ(errorOf(data), "knots must increase");
    data = lookData();
    data.curve_y.pop_back();
    EXPECT_EQ(errorOf(data), "wrong number of values");
    data = lookData();
    data.colour_stage = stage();
    data.colour_stage->luma_weights[1] = 0.0f;
    EXPECT_EQ(errorOf(data), "bad luma weights");
    data.colour_stage = stage();
    data.colour_stage->saturation_gain[5] = 0.0f;
    EXPECT_EQ(errorOf(data), "saturation must be positive");

    color::CameraProfile base = srgbCamera(WARM, DAYLIGHT);
    base.calibration_temperatures[1] = 0.0f;
    EXPECT_EQ(errorOf(lookData(), base), "the camera has an unknown calibration temperature");
    base.calibration_temperatures.pop_back();
    EXPECT_EQ(errorOf(lookData(), base), "the camera has a colour matrix without a temperature");
}
