#include <gtest/gtest.h>
#include <logic/controls.h>
#include <logic/label_timer.h>
#include "test_support.h"
#include "text_support.h"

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
    for (const ControlSection & section : describeControls(ENGLISH, document, shown))
        result.insert(result.end(), section.controls.begin(), section.controls.end());
    return result;
}
}

TEST(Controls, EverySettingOutsideTheToolsHasOneControl)
{
    const auto photo = document();
    const auto controls = allControls(photo.get(), photo->state().get());
    EXPECT_EQ(controls.size(), core::paramList().size() - 4);
    for (const core::ParamInfo & param : core::paramList())
    {
        if (param.id == param::crop || param.id == param::angle || param.id == param::turn || param.id == param::spots)
            continue;
        const auto control = std::ranges::find(controls, param.name, &Control::name);
        ASSERT_NE(control, controls.end()) << param.name;
        EXPECT_EQ(control->label, param.label);
        EXPECT_EQ(control->kind == ControlKind::Slider, param.type == core::ParamType::Number) << param.name;
        EXPECT_EQ(control->kind == ControlKind::Choice, param.type == core::ParamType::Name || param.type == core::ParamType::Switch) << param.name;
        EXPECT_FALSE(control->changed) << param.name;
    }
}

TEST(Controls, OnlyKnownSectionsWithATitleFold)
{
    const auto photo = document();
    model::EditState state = *photo->state();
    state.tone.exposure = 1.0f;
    const auto sections = describeControls(ENGLISH, photo.get(), &state, {"profile", "light", "gone"});
    std::vector<std::string> ids;
    for (const ControlSection & section : sections)
    {
        ids.push_back(section.id);
        EXPECT_EQ(section.folded, section.id == "light");
        EXPECT_EQ(section.changed, section.id == "light");
    }
    EXPECT_EQ(ids, (std::vector<std::string>{"profile", "light", "colour", "curve", "detail", "lens"}));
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

TEST(LabelTimer, ShowsALabelOnceUntilThePointerHasBeenElsewhere)
{
    const int control = 0;
    LabelTimer timer;
    timer.move(&control, 0.0);
    timer.move(&control, 500.0);
    EXPECT_FALSE(timer.takeDue(1000.0));
    EXPECT_TRUE(timer.takeDue(500.0 + LabelTimer::REST));
    EXPECT_FALSE(timer.takeDue(9000.0));
    timer.dismiss();
    timer.move(&control, 9000.0);
    EXPECT_FALSE(timer.takeDue(20000.0));
    timer.move(nullptr, 20000.0);
    timer.move(&control, 20000.0);
    EXPECT_TRUE(timer.takeDue(21000.0));
}
