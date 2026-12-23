#include <gtest/gtest.h>
#include <logic/controls.h>
#include "test_support.h"

using namespace desktop;

namespace
{
const core::ParamInfo & info(model::ParamId id)
{
    return *core::findParam(id);
}

std::vector<Control> allControls(const core::Document * document, const model::EditState * shown)
{
    std::vector<Control> result;
    for (const ControlSection & section : describeControls(document, shown))
        result.insert(result.end(), section.controls.begin(), section.controls.end());
    return result;
}

Control controlOf(const core::Document & document, model::ParamId id)
{
    for (const Control & control : allControls(&document, document.state().get()))
        if (control.name == info(id).name)
            return control;
    return {};
}
}

TEST(Controls, EverySettingOfTheCoreHasOneControl)
{
    const auto photo = document();
    const auto controls = allControls(photo.get(), photo->state().get());
    EXPECT_EQ(controls.size(), core::paramList().size());
    for (const core::ParamInfo & param : core::paramList())
    {
        const auto control = std::ranges::find(controls, param.name, &Control::name);
        ASSERT_NE(control, controls.end()) << param.name;
        EXPECT_EQ(control->label, param.label);
        EXPECT_EQ(control->kind == ControlKind::Slider, param.type == core::ParamType::Number) << param.name;
        EXPECT_EQ(control->kind == ControlKind::Choice, param.type == core::ParamType::Name) << param.name;
        EXPECT_FALSE(control->changed) << param.name;
    }
}

TEST(Controls, HaveNoValuesWithoutAPhoto)
{
    const auto controls = allControls(nullptr, nullptr);
    EXPECT_EQ(controls.size(), core::paramList().size());
    for (const Control & control : controls)
        EXPECT_TRUE(control.text.empty() && !control.changed);
}

TEST(Controls, ShowTheValueAndTheUnit)
{
    const auto photo = document();
    EXPECT_EQ(controlOf(*photo, param::exposure).text, "0 EV");
    EXPECT_EQ(controlOf(*photo, param::shadows).text, "+5");
    change(*photo, param::exposure, 0.7f);
    const Control exposure = controlOf(*photo, param::exposure);
    EXPECT_EQ(exposure.text, "+0.70 EV");
    EXPECT_TRUE(exposure.changed);
    EXPECT_FLOAT_EQ(exposure.fill_start, 0.5f);
    EXPECT_NEAR(exposure.fill_size, 0.035f, 1e-5f);
    EXPECT_TRUE(controlOf(*photo, param::temperature).text.ends_with(" K"));
}

TEST(Controls, ShowWhichChoiceIsMade)
{
    const auto photo = document();
    EXPECT_EQ(controlOf(*photo, param::white_balance_mode).choices,
        (std::vector<ControlChoice>{{"as_shot", "As shot", true}, {"custom", "Custom", false}}));
    change(*photo, param::tint, 12.0f);
    EXPECT_EQ(controlOf(*photo, param::white_balance_mode).choices,
        (std::vector<ControlChoice>{{"as_shot", "As shot", false}, {"custom", "Custom", true}}));
}

TEST(Controls, ShowTheNameOfTheProfileAndTheCurve)
{
    const auto photo = document();
    EXPECT_EQ(controlOf(*photo, param::profile).text, "Standard");
    EXPECT_EQ(controlOf(*photo, param::tone_curve).text, "Straight");
    change(*photo, param::tone_curve, color::ToneCurve{{{0.0f, 0.1f}, {0.5f, 0.5f}, {1.0f, 0.9f}}});
    EXPECT_EQ(controlOf(*photo, param::tone_curve).text, "3 points");
    EXPECT_TRUE(controlOf(*photo, param::tone_curve).changed);
}

TEST(SliderScale, ReachesBothEndsAndComesBack)
{
    for (const core::ParamInfo & param : core::paramList())
    {
        const core::NumberRange * range = rangeOf(param);
        if (!range)
            continue;
        EXPECT_EQ(valueAt(*range, 0.0f), range->min) << param.name;
        EXPECT_EQ(valueAt(*range, 1.0f), range->max) << param.name;
        EXPECT_EQ(valueAt(*range, -3.0f), range->min) << param.name;
        EXPECT_EQ(valueAt(*range, 7.0f), range->max) << param.name;
        for (float position = 0.05f; position < 1.0f; position += 0.05f)
        {
            const float value = valueAt(*range, position);
            EXPECT_NEAR(positionOf(*range, value), position, 0.005f) << param.name;
            EXPECT_EQ(valueAt(*range, positionOf(*range, value)), value) << param.name;
        }
    }
}

TEST(SliderScale, IsLogarithmicForTheTemperature)
{
    const core::NumberRange & range = *rangeOf(info(param::temperature));
    EXPECT_NEAR(valueAt(range, 0.5f), std::sqrt(range.min * range.max), 1.0f);
}

TEST(SliderScale, KeepsValuesOutsideTheRangeOnTheRail)
{
    const core::NumberRange & range = *rangeOf(info(param::tint));
    EXPECT_EQ(positionOf(range, 130.0f), 1.0f);
    EXPECT_EQ(positionOf(range, -130.0f), 0.0f);
}

TEST(SliderScale, StepsOfTheArrowKeys)
{
    EXPECT_FLOAT_EQ(nextValue(*rangeOf(info(param::exposure)), 0.7f, 1), 0.8f);
    EXPECT_FLOAT_EQ(nextValue(*rangeOf(info(param::tint)), 5.0f, -1), 4.0f);
    EXPECT_FLOAT_EQ(nextValue(*rangeOf(info(param::temperature)), 5000.0f, 1), 5050.0f);
    EXPECT_FLOAT_EQ(nextValue(*rangeOf(info(param::exposure)), 10.0f, 1), 10.0f);
}

TEST(TypedNumbers, AcceptWhatPeopleWrite)
{
    const core::ParamInfo & exposure = info(param::exposure);
    EXPECT_EQ(parseNumber(exposure, "0.7"), 0.7f);
    EXPECT_EQ(parseNumber(exposure, " +0,70 ev "), 0.7f);
    EXPECT_EQ(parseNumber(exposure, "-1"), -1.0f);
    EXPECT_EQ(parseNumber(exposure, "\xE2\x88\x92" "1.5 EV"), -1.5f);
    EXPECT_EQ(parseNumber(info(param::temperature), "5 500K"), 5500.0f);
    for (const char * wrong : {"", "EV", "abc", "1.2.3", "nan", "inf", "1e99", "--1", "+-1", "5 m"})
        EXPECT_FALSE(parseNumber(exposure, wrong)) << wrong;
}

TEST(TypedNumbers, ReadBackWhatIsShown)
{
    for (const core::ParamInfo & param : core::paramList())
        if (const core::NumberRange * range = rangeOf(param))
            for (const float position : {0.0f, 0.31f, 0.5f, 1.0f})
            {
                const float value = valueAt(*range, position);
                EXPECT_EQ(parseNumber(param, formatNumber(param, value)), value) << param.name;
            }
}
