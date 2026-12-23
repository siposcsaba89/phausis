#include "test_support.h"
#include <cmath>
#include <color/conversion.h>
#include <color/profile.h>

namespace
{
const Eigen::Vector3f WARM(0.8f, 1.0f, 0.4f);
const Eigen::Vector3f DAYLIGHT(0.5f, 1.0f, 0.7f);

color::HueSatMap map(float value)
{
    color::HueSatMap result;
    result.hue_divisions = result.sat_divisions = result.val_divisions = 1;
    result.hue_step = result.val_step = 1;
    result.deltas.resize(1);
    result.deltas[0].hue_shift = value;
    result.deltas[0].sat_scale = value + 1.0f;
    result.deltas[0].val_scale = value + 2.0f;
    return result;
}

Eigen::Vector3f toSrgb(const color::UserCameraProfile & user, const Eigen::Vector3f & camera)
{
    return user.T_Final_RGB * user.T_RGB_Cam * camera;
}
}

TEST(Profile, NeutralBecomesWhiteWithForwardMatrix)
{
    const color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    color::UserCameraProfile user;
    user.updateCameraProfile(profile, DAYLIGHT);
    EXPECT_NEAR(user.color_params.color_temprature.temperature(), 6500.0f, 60.0f);
    expectNear(user.camera_white, DAYLIGHT, 0.002f);
    expectNear(toSrgb(user, DAYLIGHT), Eigen::Vector3f::Ones(), 0.003f);
}

TEST(Profile, NeutralBecomesWhiteWithoutForwardMatrix)
{
    color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    profile.T_ForwardMatrices.clear();
    color::UserCameraProfile user;
    user.updateCameraProfile(profile, WARM);
    const Eigen::Vector3f white = toSrgb(user, WARM);
    expectNear(white / white.y(), Eigen::Vector3f::Ones(), 0.005f);
}

TEST(Profile, WhiteBalancedCameraColoursAreKept)
{
    const color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    color::UserCameraProfile user;
    user.updateCameraProfile(profile, DAYLIGHT);
    const Eigen::Vector3f colour(0.7f, 0.3f, 0.1f);
    expectNear(toSrgb(user, colour.cwiseProduct(DAYLIGHT)), colour, 0.003f);
}

TEST(Profile, TemperatureAndNeutralAgree)
{
    const color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    color::UserCameraProfile from_neutral, from_temperature;
    from_neutral.updateCameraProfile(profile, Eigen::Vector3f(0.65f, 1.0f, 0.55f));
    from_temperature.color_params.color_temprature = from_neutral.color_params.color_temprature;
    from_temperature.updateCameraProfile(profile);
    expectNear(from_temperature.camera_white, Eigen::Vector3f(0.65f, 1.0f, 0.55f), 0.002f);
    expectNear(from_temperature.T_RGB_Cam, from_neutral.T_RGB_Cam, 0.0f);
}

TEST(Profile, HueSatMapsAreBlendedByInverseTemperature)
{
    color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    profile.hue_sat_map = {map(0.0f), map(10.0f)};
    color::UserCameraProfile user;
    user.color_params.color_temprature.setTempTint(4000.0f, 0.0f);
    user.updateCameraProfile(profile);
    const float daylight_share = 1.0f - (1 / 4000.0f - 1 / 6500.0f) / (1 / 3000.0f - 1 / 6500.0f);
    ASSERT_EQ(user.hue_sat_map_I.deltas.size(), 1u);
    EXPECT_NEAR(user.hue_sat_map_I.deltas[0].hue_shift, 10.0f * daylight_share, 1e-3f);
    EXPECT_NEAR(user.hue_sat_map_I.deltas[0].sat_scale, 10.0f * daylight_share + 1.0f, 1e-3f);
    EXPECT_NEAR(user.hue_sat_map_I.deltas[0].val_scale, 10.0f * daylight_share + 2.0f, 1e-3f);

    user.color_params.color_temprature.setTempTint(2500.0f, 0.0f);
    user.updateCameraProfile(profile);
    EXPECT_FLOAT_EQ(user.hue_sat_map_I.deltas[0].hue_shift, 0.0f);
    user.color_params.color_temprature.setTempTint(8000.0f, 0.0f);
    user.updateCameraProfile(profile);
    EXPECT_FLOAT_EQ(user.hue_sat_map_I.deltas[0].hue_shift, 10.0f);
}

TEST(Profile, ExposureWhiteAndBlack)
{
    color::ColorParameters params;
    params.gain = 1.0f;
    params.shadow_scale = 1.0f;
    params.exposure = 1.0f;
    EXPECT_FLOAT_EQ(params.calculateExposure(0.5f), 1.5f);
    EXPECT_FLOAT_EQ(params.calculateWhite(0.0f), 0.5f);
    EXPECT_FLOAT_EQ(params.calculateBlack(0.0f), 0.005f);
    params.gain = 0.5f;
    EXPECT_FLOAT_EQ(params.calculateExposure(0.0f), 2.0f);
    params.gain = 1.0f;
    params.exposure = -2.0f;
    EXPECT_FLOAT_EQ(params.calculateWhite(0.0f), 1.0f);
    params.shadows = 5000.0f;
    EXPECT_FLOAT_EQ(params.calculateBlack(0.0f), 0.99f);
}

TEST(Profile, CameraLookContainsTheDefaultBlackPoint)
{
    color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    color::UserCameraProfile user;
    user.color_params.gain = 1.0f;
    user.color_params.shadow_scale = 1.0f;
    user.updateCameraProfile(profile);
    EXPECT_FLOAT_EQ(user.black(), 0.005f);
    profile.look = std::make_shared<color::CameraLook>();
    EXPECT_FLOAT_EQ(user.black(), 0.0f);
}

TEST(Profile, IlluminantTemperatures)
{
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_StandardLightA), 2850.0f);
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_D65), 6500.0f);
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_Unknown), 0.0f);
}

TEST(Profile, IdComparesNameAndVersion)
{
    const color::ProfileId id{"Canon EOS 77D", 1};
    EXPECT_EQ(id, (color::ProfileId{"Canon EOS 77D", 1}));
    EXPECT_NE(id, (color::ProfileId{"Canon EOS 77D", 2}));
    EXPECT_NE(id, (color::ProfileId{"ILCE-7M3", 1}));
}
