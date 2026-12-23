#include <algorithm>
#include <gtest/gtest.h>
#include <color/camera_look.h>
#include <color/conversion.h>

namespace code = color;
#include "before_move_cases.h"
#include "before_move_values.h"

namespace before_move
{
void update(color::UserCameraProfile & user, const color::CameraProfile & profile)
{
    user.updateCameraProfile(profile);
}

void update(color::UserCameraProfile & user, const color::CameraProfile & profile, const Eigen::Vector2f & xy_white)
{
    user.updateCameraProfile(profile, xy_white);
}

void update(color::UserCameraProfile & user, const color::CameraProfile & profile, const Eigen::Vector3f & neutral)
{
    user.updateCameraProfile(profile, neutral);
}

color::CameraProfile lookProfile(const LookInput & input, const color::CameraProfile & base)
{
    color::CameraLookData data;
    data.camera_to_srgb = Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(input.matrix.data());
    data.curve_x = input.curve_x;
    data.curve_y = input.curve_y;
    data.colour_stage.emplace();
    std::ranges::copy(input.luma_weights, data.colour_stage->luma_weights.begin());
    std::ranges::copy(input.chroma_matrix, data.colour_stage->chroma_matrix.begin());
    std::ranges::copy(input.saturation_luma, data.colour_stage->saturation_luma.begin());
    std::ranges::copy(input.saturation_gain, data.colour_stage->saturation_gain.begin());
    data.hue_sat_map = hueSatMap(input.map_size[0], input.map_size[1], input.map_size[2], 2.3f, 0.02f, 0.01f);
    return color::makeCameraLookProfile(data, base).value();
}
}

TEST(BeforeMove, SameValuesAsTheOldCode)
{
    const before_move::Cases cases = before_move::allCases();
    ASSERT_EQ(cases.size(), BEFORE_MOVE_VALUES.size());
    for (size_t c = 0; c < cases.size(); ++c)
    {
        const auto & [name, values] = cases[c];
        const auto & [expected_name, expected] = BEFORE_MOVE_VALUES[c];
        SCOPED_TRACE(name);
        ASSERT_EQ(name, expected_name);
        ASSERT_EQ(values.size(), expected.size());
        for (size_t i = 0; i < values.size(); ++i)
            EXPECT_EQ(values[i], expected[i]) << "value " << i;
    }
}

TEST(BeforeMove, NothingIsPrinted)
{
    const color::CameraProfile profile = before_move::dngProfile();
    testing::internal::CaptureStdout();
    color::UserCameraProfile user;
    user.updateCameraProfile(profile, Eigen::Vector3f(0.56f, 1.0f, 0.55f));
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "");
}
