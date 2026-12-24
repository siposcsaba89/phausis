#include "test_support.h"
#include <limits>
#include <core/edit_rules.h>

namespace
{
const float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
const float ENDLESS = std::numeric_limits<float>::infinity();

class EditRules : public testing::Test
{
protected:
    ErrorCode errorOf(model::ParamId id, const model::ParamValue & value)
    {
        const auto result = core::checkValue(id, value, m_profiles);
        EXPECT_FALSE(result);
        return result ? ErrorCode::NotFound : result.error().code;
    }

    model::ParamValue valueOf(model::ParamId id, const model::ParamValue & value)
    {
        return core::checkValue(id, value, m_profiles).value();
    }

    core::PhotoProfiles m_profiles{std::make_shared<const model::PhotoInfo>(photoInfo()), store()};
};
}

TEST_F(EditRules, RejectsNumbersThatAreNotFinite)
{
    for (model::ParamId id : {param::temperature, param::tint, param::exposure, param::shadows})
        for (float value : {NOT_A_NUMBER, ENDLESS, -ENDLESS})
            EXPECT_EQ(errorOf(id, value), ErrorCode::InvalidValue);
}

TEST_F(EditRules, RejectsNumbersOutOfRange)
{
    const std::map<model::ParamId, std::pair<float, float>> ranges = {
        {param::temperature, {1700.0f, 50000.0f}},
        {param::tint, {-100.0f, 100.0f}},
        {param::exposure, {-10.0f, 10.0f}},
        {param::shadows, {-100.0f, 100.0f}},
        {param::saturation, {-100.0f, 100.0f}},
    };
    for (const auto & [id, range] : ranges)
    {
        EXPECT_EQ(valueOf(id, range.first), model::ParamValue(range.first));
        EXPECT_EQ(valueOf(id, range.second), model::ParamValue(range.second));
        EXPECT_EQ(errorOf(id, range.first - 0.1f), ErrorCode::InvalidValue);
        EXPECT_EQ(errorOf(id, range.second + 0.1f), ErrorCode::InvalidValue);
    }
}

TEST_F(EditRules, ConvertsWholeNumbersAndRejectsOtherTypes)
{
    EXPECT_EQ(valueOf(param::exposure, 2), model::ParamValue(2.0f));
    EXPECT_EQ(errorOf(param::exposure, std::numeric_limits<int>::max()), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::exposure, true), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::exposure, "1.0"), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::exposure, color::ToneCurve()), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::tone_curve, 1.0f), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::profile, 1), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::white_balance_mode, true), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(model::ParamId(1000), 1.0f), ErrorCode::InvalidValue);
}

TEST_F(EditRules, WhiteBalanceModeIsOneOfTwoNames)
{
    EXPECT_EQ(valueOf(param::white_balance_mode, "as_shot"), model::ParamValue("as_shot"));
    EXPECT_EQ(valueOf(param::white_balance_mode, "custom"), model::ParamValue("custom"));
    EXPECT_EQ(errorOf(param::white_balance_mode, "auto"), ErrorCode::InvalidValue);
}

TEST_F(EditRules, ProfileMustExistForThePhoto)
{
    EXPECT_EQ(valueOf(param::profile, "Neutral look@1"), model::ParamValue("Neutral look@1"));
    EXPECT_EQ(errorOf(param::profile, "Neutral look"), ErrorCode::InvalidValue);
    EXPECT_EQ(errorOf(param::profile, "Neutral look@2"), ErrorCode::ProfileMissing);
}

TEST_F(EditRules, CurvePointsAreSorted)
{
    const color::ToneCurve mixed{{{1.0f, 0.9f}, {0.0f, 0.1f}, {0.5f, 0.4f}}};
    const color::ToneCurve sorted{{{0.0f, 0.1f}, {0.5f, 0.4f}, {1.0f, 0.9f}}};
    EXPECT_EQ(valueOf(param::tone_curve, mixed), model::ParamValue(sorted));
    EXPECT_EQ(valueOf(param::tone_curve, color::ToneCurve()), model::ParamValue(color::ToneCurve()));
}

TEST_F(EditRules, RejectsBadCurves)
{
    const std::vector<Eigen::Vector2f> bad[] = {
        {{0.5f, 0.5f}},
        {{0.5f, 0.2f}, {0.5f, 0.8f}},
        {{0.0f, 0.0f}, {0.5f, 0.2f}, {0.5f, 0.8f}, {1.0f, 1.0f}},
        {{0.0f, 0.0f}, {1e-40f, 1.0f}},
        {{0.0f, 0.0f}, {1.0f, NOT_A_NUMBER}},
        {{0.0f, 0.0f}, {ENDLESS, 1.0f}},
        {{NOT_A_NUMBER, 0.0f}, {1.0f, 1.0f}},
        {{-0.1f, 0.0f}, {1.0f, 1.0f}},
        {{0.0f, 0.0f}, {1.0f, 1.1f}},
    };
    for (const auto & points : bad)
        EXPECT_EQ(errorOf(param::tone_curve, color::ToneCurve{points}), ErrorCode::InvalidValue);
}

TEST_F(EditRules, PatchWithAsShotAndNumbersIsRejected)
{
    for (model::ParamId id : {param::temperature, param::tint})
    {
        const model::ParamValue number = id == param::temperature ? 5000.0f : 10.0f;
        const auto conflict = core::checkPatch({{{param::white_balance_mode, "as_shot"}, {id, number}}}, m_profiles);
        ASSERT_FALSE(conflict);
        EXPECT_EQ(conflict.error().code, ErrorCode::InvalidValue);
        EXPECT_TRUE(core::checkPatch({{{param::white_balance_mode, "custom"}, {id, number}}}, m_profiles));
    }
}

TEST_F(EditRules, PatchChangesOnlyItsValues)
{
    model::EditState state;
    state.profile = STANDARD.id;
    state.white_balance.custom.emplace(4000.0f, 5.0f);
    state.tone = {.exposure = 1.0f, .contrast = 20.0f, .curve = {{{0.0f, 0.0f}, {1.0f, 0.9f}}}};
    EXPECT_EQ(core::applyPatch(state, {}, m_profiles), state);

    model::EditState expected = state;
    expected.tone.exposure = 0.7f;
    expected.profile = NEUTRAL.id;
    const model::EditPatch patch{{{param::exposure, 0.7f}, {param::profile, "Neutral look@1"}}};
    EXPECT_EQ(core::applyPatch(state, patch, m_profiles), expected);
}

TEST_F(EditRules, CustomModeKeepsTheCalculatedNumbers)
{
    const model::EditState state;
    const color::ColorTemperature as_shot = m_profiles.whiteBalance(state);
    const auto custom = core::applyPatch(state, {{{param::white_balance_mode, "custom"}}}, m_profiles);
    EXPECT_EQ(custom.white_balance.custom,
              (model::WhiteBalance::Custom{as_shot.temperature(), as_shot.tint()}));
}
