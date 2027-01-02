#include "workspace_support.h"
#include <set>
#include <core/edit_rules.h>

namespace
{
const color::ToneCurve CURVE{{{0.0f, 0.1f}, {0.33333334f, 0.4f}, {1.0f, 0.9f}}};

/// Another valid value for every type, so that a new parameter is tested without a change here.
model::ParamValue otherValue(const core::ParamInfo & info, const model::ParamValue & now)
{
    switch (info.type)
    {
    case core::ParamType::Number:
    {
        const auto & range = std::get<core::NumberRange>(info.limits);
        const float value = range.min + (range.max - range.min) * 0.37f;
        return value == std::get<float>(now) ? range.max : value;
    }
    case core::ParamType::Name:
        for (const std::string_view name : std::get<std::vector<std::string_view>>(info.limits))
            if (name != std::get<std::string>(now))
                return std::string(name);
        break;
    case core::ParamType::Profile: return color::toString(NEUTRAL.id);
    case core::ParamType::Curve: return CURVE;
    case core::ParamType::Switch: return !std::get<bool>(now);
    case core::ParamType::Spots: return model::Spots{{{0.1f, 0.33333334f}, 0.004f, {0.2f, 0.3f}, true}, {{0.5f, 0.5f}, 0.01f, {0.7f, 0.5f}}};
    case core::ParamType::LocalAdjustments:
        return model::LocalAdjustments{{model::LinearShape{{0.1f, -0.2f}, {0.33333334f, 1.5f}}, {.exposure = -1.5f, .saturation = 20.0f}},
            {model::RadialShape{{0.5f, 0.4f}, 0.1f, 0.2f, 30.0f, 0.7f, true}, {.contrast = 10.0f, .highlights = -50.0f, .shadows = 5.0f}}};
    case core::ParamType::Crop: return color::Crop{0.1f, 0.25f, 0.33333334f, 0.7f};
    }
    ADD_FAILURE() << info.name << " has no other value";
    return now;
}

class ParamList : public WorkspaceTest
{
protected:
    CommandResult apply(model::EditPatch patch)
    {
        Outcome outcome;
        core::apply(*workspace, A, std::move(patch), Operation::SetSeveral, Actor::User, outcome.done());
        settle();
        return outcome.result.value().value();
    }
    CommandResult reset(std::set<model::ParamId> settings)
    {
        Outcome outcome;
        core::reset(*workspace, A, std::move(settings), Actor::User, outcome.done());
        settle();
        return outcome.result.value().value();
    }
    const model::EditState & state()
    {
        return *loaded(A).state();
    }
};
}

TEST_F(ParamList, DescribesEverySettingOnce)
{
    std::set<std::string_view> names, labels;
    for (size_t i = 0; i < core::paramList().size(); ++i)
    {
        const core::ParamInfo & info = core::paramList()[i];
        EXPECT_EQ(info.id, model::ParamId(i));
        EXPECT_TRUE(names.insert(info.name).second) << info.name;
        EXPECT_TRUE(labels.insert(info.label).second) << info.label;
        EXPECT_EQ(core::findParam(info.id), &info);
        EXPECT_EQ(core::findParam(info.name), &info);
        EXPECT_EQ(core::findAction(core::nameOf(info.id)), core::Action(info.id));
        EXPECT_EQ(std::holds_alternative<core::NumberRange>(info.limits), info.type == core::ParamType::Number);
        EXPECT_EQ(std::holds_alternative<std::vector<std::string_view>>(info.limits),
                  info.type == core::ParamType::Name);
    }
    EXPECT_EQ(core::findParam("Exposure"), nullptr);
    EXPECT_EQ(core::findParam(model::ParamId(1000)), nullptr);
}

TEST_F(ParamList, DefaultsAreValidAndMatchAnUneditedPhoto)
{
    const core::Document & photo = loaded(A);
    for (const core::ParamInfo & info : core::paramList())
    {
        const model::ParamValue value = core::currentValue(*photo.state(), info.id, photo.profiles());
        EXPECT_TRUE(core::checkValue(info.id, value, photo.profiles())) << info.name;
        EXPECT_EQ(core::storedValue(*photo.state(), info.id).has_value(),
                  info.default_rule != core::DefaultRule::AsShot);
        if (info.default_rule == core::DefaultRule::Fixed)
            EXPECT_EQ(core::storedValue({}, info.id), value) << info.name;
    }
}

TEST_F(ParamList, EveryParameterChangesTheEditIsSavedAndCanBeUndone)
{
    for (const core::ParamInfo & info : core::paramList())
    {
        SCOPED_TRACE(info.name);
        files->files.erase(editOf(A));
        start();
        const model::EditState before = state();
        const model::ParamValue value = otherValue(info,
            core::currentValue(before, info.id, workspace->find(A)->profiles()));
        EXPECT_TRUE(apply({{{info.id, value}}}).changed);
        const model::EditState after = state();
        EXPECT_NE(after, before);
        EXPECT_EQ(core::storedValue(after, info.id), value);

        waitForSave();
        start();
        EXPECT_EQ(state(), after);
        core::undo(*workspace, A, nullptr);
        settle();
        EXPECT_EQ(state(), before);
        core::redo(*workspace, A, nullptr);
        settle();
        EXPECT_EQ(state(), after);

        EXPECT_TRUE(reset({info.id}).changed);
        EXPECT_EQ(state(), before);
        EXPECT_FALSE(reset({info.id}).changed);
    }
}

TEST_F(ParamList, ResetOfSeveralSettingsIsOneEntry)
{
    const model::EditState before = state();
    model::EditPatch patch;
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
    {
        all.insert(info.id);
        if (info.id != param::white_balance_mode)
            patch.values.emplace(info.id, otherValue(info,
                core::currentValue(before, info.id, workspace->find(A)->profiles())));
    }
    apply(patch);
    EXPECT_FALSE(reset({}).changed);
    reset({param::exposure, param::tone_curve});
    EXPECT_EQ(state().tone.exposure, 0.0f);
    EXPECT_TRUE(state().tone.curve.points.empty());
    EXPECT_EQ(state().tone.shadows, std::get<float>(patch.values.at(param::shadows)));
    EXPECT_TRUE(reset(all).changed);
    EXPECT_EQ(state(), before);
    EXPECT_EQ(workspace->find(A)->history().entries().size(), 4u);
}

TEST_F(ParamList, ResetOfTemperatureKeepsTheTint)
{
    const core::Document & photo = loaded(A);
    const color::ColorTemperature as_shot = photo.profiles().whiteBalance(*photo.state());
    apply({{{param::temperature, 3000.0f}, {param::tint, 40.0f}}});
    reset({param::temperature});
    EXPECT_EQ(state().white_balance.custom, (model::WhiteBalance::Custom{as_shot.temperature(), 40.0f}));
    reset({param::tint});
    EXPECT_FALSE(state().white_balance.custom);
}

TEST_F(ParamList, NoiseReductionFitsItsTwoValues)
{
    using model::NoiseReduction;
    const auto noise = [&] { return state().detail; };
    apply({{{param::colour_noise, 80.0f}}});
    EXPECT_EQ(noise(), (model::Detail{NoiseReduction::Custom, 50.0f, 80.0f, 50.0f}));
    apply({{{param::noise_reduction, "off"}}});
    EXPECT_EQ(noise(), (model::Detail{NoiseReduction::Off, 0.0f, 0.0f, 50.0f}));
    apply({{{param::brightness_noise, 30.0f}}});
    EXPECT_EQ(noise(), (model::Detail{NoiseReduction::Custom, 30.0f, 0.0f, 50.0f}));
    reset({param::brightness_noise});
    EXPECT_EQ(noise(), (model::Detail{NoiseReduction::Custom, 50.0f, 0.0f, 50.0f}));
    reset({param::colour_noise});
    EXPECT_EQ(noise(), model::Detail());

    Outcome other;
    core::apply(*workspace, A, {{{param::noise_reduction, "off"}, {param::colour_noise, 5.0f}}}, Operation::SetSeveral, Actor::User,
        other.done());
    settle();
    EXPECT_EQ(other.error(), ErrorCode::InvalidValue);
}

TEST_F(ParamList, EditsFromBeforeTheDetailAndLensSettingsKeepTheirLook)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 1, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"label": "Exposure", "actor": "user", "state": {"profile": "Standard look@1", "exposure": 1.0}}]})";
    EXPECT_EQ(state().detail, (model::Detail{model::NoiseReduction::Off, 0.0f, 0.0f, 0.0f, false}));
    EXPECT_EQ(state().lens, (model::LensCorrections{false, false, false}));
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
        all.insert(info.id);
    reset(all);
    EXPECT_EQ(state().detail, model::Detail());
    EXPECT_EQ(state().lens, model::LensCorrections());
}

TEST_F(ParamList, TheValueASettingHasIsAlwaysAccepted)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 1, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"label": "Point", "actor": "user", "state": {"profile": "Gone@4", "white_balance_mode": "custom",
         "temperature": 1234.5, "tint": -321.7, "exposure": 12}}]})";
    const model::EditState before = state();
    model::EditPatch patch;
    for (const core::ParamInfo & info : core::paramList())
        patch.values.emplace(info.id, core::storedValue(before, info.id).value());
    EXPECT_FALSE(apply(patch).changed);
    patch.values[param::shadows] = 7.0f;
    EXPECT_TRUE(apply(patch).changed);
    EXPECT_EQ(state().white_balance, before.white_balance);
    EXPECT_EQ(state().profile, before.profile);

    Outcome other;
    core::apply(*workspace, A, {{{param::tint, -321.6f}}}, Operation::SetSeveral, Actor::User, other.done());
    settle();
    EXPECT_EQ(other.error(), ErrorCode::InvalidValue);
}
