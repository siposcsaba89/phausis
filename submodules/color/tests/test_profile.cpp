#include "test_support.h"
#include <cmath>
#include <functional>
#include <color/conversion.h>
#include <color/profile.h>
#include <color/profile_store.h>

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

TEST(Profile, ExposureAndBlack)
{
    color::ColorParameters params;
    params.gain = 1.0f;
    params.shadow_scale = 1.0f;
    params.exposure = 1.0f;
    EXPECT_FLOAT_EQ(params.calculateExposure(0.5f, 1.0f), 1.5f);
    EXPECT_FLOAT_EQ(params.calculateExposure(-0.5f, 2.0f), 0.5f);
    EXPECT_FLOAT_EQ(params.calculateExposure(-3.0f, 2.0f), 0.0f);
    EXPECT_FLOAT_EQ(params.calculateBlack(), 0.005f);
    params.gain = 0.5f;
    EXPECT_FLOAT_EQ(params.calculateExposure(0.0f, 1.0f), 2.0f);
    params.gain = 1.0f;
    params.shadows = 5000.0f;
    EXPECT_FLOAT_EQ(params.calculateBlack(), 0.99f);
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

TEST(Profile, TheDefaultBlackFollowsANegativeExposureAndTheUsersPartDoesNot)
{
    const color::CameraProfile standard = srgbCamera(WARM, DAYLIGHT);
    color::CameraProfile with_look = standard;
    with_look.look = std::make_shared<color::CameraLook>();
    color::CameraProfile natural = standard;
    natural.is_natural = true;
    const auto black = [](const color::CameraProfile & profile, float exposure, float change) {
        color::UserCameraProfile user;
        user.color_params.gain = 1.0f;
        user.color_params.shadow_scale = 1.0f;
        user.color_params.exposure = exposure;
        user.color_params.shadows -= change;
        user.updateCameraProfile(profile);
        return user.black();
    };
    for (const float change : {0.0f, -31.464f, 24.9375f}) // Blacks at 0, -60 and +50
    {
        const float added = -0.001f * change;
        EXPECT_NEAR(black(standard, -2.0f, change), 0.00125f + added, 1e-7f);
        EXPECT_NEAR(black(standard, 0.0f, change), 0.005f + added, 1e-7f);
        EXPECT_EQ(black(standard, 2.0f, change), black(standard, 0.0f, change));
        for (const float exposure : {-2.0f, 0.0f, 2.0f})
        {
            EXPECT_NEAR(black(with_look, exposure, change), added, 1e-7f);
            EXPECT_NEAR(black(natural, exposure, change), added, 1e-7f);
        }
    }
}

TEST(Profile, IlluminantTemperatures)
{
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_StandardLightA), 2850.0f);
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_D65), 6500.0f);
    EXPECT_FLOAT_EQ(color::illuminantToTemperature(color::LIGHT_SOURCE_Unknown), 0.0f);
}

TEST(Profile, IdIsWrittenAsNameAndVersion)
{
    const color::ProfileId id{"Canon EOS 77D", 12};
    EXPECT_EQ(color::toString(id), "Canon EOS 77D@12");
    EXPECT_EQ(color::parseProfileId("Canon EOS 77D@12"), id);
    const color::ProfileId with_at{"me@home@work", 3};
    EXPECT_EQ(color::parseProfileId(color::toString(with_at)), with_at);
}

TEST(Profile, RejectsBadIds)
{
    for (const char * text : {"", "Canon", "@1", "Canon@", "Canon@x", "Canon@1x", "Canon@1.5", "Canon@ 1", "Canon@-1",
                              "Canon@99999999999"})
        EXPECT_FALSE(color::parseProfileId(text)) << text;
}

TEST(Profile, ContentIdFollowsTheContent)
{
    const color::CameraProfile original = [] {
        color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
        profile.hue_sat_map = {map(0.0f), map(10.0f)};
        return profile;
    }();
    const color::ProfileId id = color::contentId(original);
    EXPECT_EQ(color::parseProfileId(color::toString(id)), id);

    color::CameraProfile same = original;
    same.name = "another name";
    same.hue_sat_map[0].deltas[0].tmp_val = 5.0f;
    EXPECT_EQ(color::contentId(same), id);

    const std::function<void(color::CameraProfile &)> changes[] = {
        [](auto & p) { p.T_ColorMatrices[1](0, 1) += 0.001f; },
        [](auto & p) { p.T_CameraCalibrations[0](0, 0) = 1.1f; },
        [](auto & p) { p.T_ForwardMatrices.clear(); },
        [](auto & p) { p.T_AB(1, 1) = 1.1f; },
        [](auto & p) { p.calibration_temperatures[0] = 2850.0f; },
        [](auto & p) { p.hue_sat_map[1].deltas[0].sat_scale = 0.5f; },
        [](auto & p) { p.look_table = std::make_shared<color::HueSatMap>(map(1.0f)); },
        [](auto & p) { p.look = std::make_shared<color::CameraLook>(); },
        [](auto & p) { p.total_baseline_exposure = 0.5f; },
        [](auto & p) { p.is_natural = true; },
    };
    for (const auto & change : changes)
    {
        color::CameraProfile changed = original;
        change(changed);
        EXPECT_NE(color::contentId(changed), id);
    }
}

TEST(Profile, ContentIdsInSavedEditsStayTheSame)
{
    const Eigen::Matrix3f one = Eigen::Matrix3f::Identity();
    color::CameraProfile profile;
    profile.T_ColorMatrices = profile.T_CameraCalibrations = {one, one};
    profile.T_AB = one;
    profile.calibration_temperatures = {3000.0f, 6500.0f};
    profile.total_baseline_exposure = 0.5f;
    EXPECT_EQ(color::toString(color::contentId(profile)), "embedded-d1a592b3cbc2fdb3@1");
}

TEST(Profile, AsShotWhiteBalanceIsTheFormulaOfTheApp)
{
    const color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    const Eigen::Vector3f neutral(0.65f, 1.0f, 0.55f);
    const color::ColorTemperature expected = color::cameraNeutralToXy(
        neutral, profile.T_ColorMatrices[0], profile.T_ColorMatrices[1],
        profile.calibration_temperatures[0], profile.calibration_temperatures[1]);
    const color::ColorTemperature result = color::asShotWhiteBalance(neutral, profile);
    EXPECT_EQ(result.temperature(), expected.temperature());
    EXPECT_EQ(result.tint(), expected.tint());
}

TEST(Profile, AsShotWhiteBalanceWithoutUsableNeutralIsDaylight)
{
    const color::CameraProfile profile = srgbCamera(WARM, DAYLIGHT);
    const color::ColorTemperature today = color::ColorParameters().color_temprature;
    EXPECT_NEAR(today.temperature(), 5500.0f, 30.0f);
    for (const std::optional<Eigen::Vector3f> & neutral : {std::optional<Eigen::Vector3f>(),
                                                         std::optional<Eigen::Vector3f>(Eigen::Vector3f::Zero())})
    {
        const color::ColorTemperature result = color::asShotWhiteBalance(neutral, profile);
        EXPECT_EQ(result.temperature(), today.temperature());
        EXPECT_EQ(result.tint(), today.tint());
    }
}

namespace
{
class FakeStore : public color::ProfileStore
{
public:
    std::vector<color::ProfileInfo> list(const std::string & camera_model) const override
    {
        if (camera_model != "Canon EOS 700D" && camera_model != "Canon EOS REBEL T5i")
            return {};
        return {{{"700D Standard", 1}, "Camera look: Standard", "Standard", false, true}};
    }
    std::expected<color::CameraProfile, std::string> build(const color::ProfileId & id,
        const color::CameraProfile & calibration) const override
    {
        if (id != list("Canon EOS 700D")[0].id)
            return std::unexpected("unknown profile");
        color::CameraLookData data;
        data.camera_to_srgb = Eigen::Matrix3f::Identity();
        data.curve_x = data.curve_y = {0.0f, 1.0f};
        return color::makeCameraLookProfile(data, calibration);
    }
};
}
