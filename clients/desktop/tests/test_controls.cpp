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
    EXPECT_EQ(controls.size(), core::paramList().size() - 5);
    for (const core::ParamInfo & param : core::paramList())
    {
        if (param.id == param::crop || param.id == param::angle || param.id == param::turn || param.id == param::spots ||
            param.id == param::local_adjustments)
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
    EXPECT_EQ(ids, (std::vector<std::string>{"profile", "white_balance", "light", "curve", "colour", "detail", "lens"}));
}
