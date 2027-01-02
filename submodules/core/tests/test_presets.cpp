#include <core/param_list.h>
#include <core/photo_changes.h>
#include <core/presets.h>
#include "workspace_support.h"

namespace
{
class Presets : public WorkspaceTest
{
protected:
    core::PresetFiles presets{files, PRESETS};

    std::optional<ErrorCode> save(const model::PhotoId & photo, const std::string & name, std::set<model::ParamId> settings,
        bool replace = false)
    {
        std::optional<ErrorCode> error;
        core::savePreset(*workspace, photo, name, std::move(settings), replace, [&](const model::Result<void> & saved) {
            if (!saved)
                error = saved.error().code;
        });
        settle();
        return error;
    }

    void change(const model::PhotoId & photo, model::EditPatch patch)
    {
        core::apply(*workspace, photo, std::move(patch), Operation::SetSeveral, Actor::User, nullptr);
        settle();
    }

    std::string & text(const std::string & file) { return files->files.at(PRESETS / file); }
};
}

TEST_F(Presets, EverySettingComesBackAndTheFileIsReadable)
{
    change(A, {{{param::exposure, 0.7f}, {param::shadows, 20.0f}, {param::temperature, 4321.0f}, {param::turn, "90"},
        {param::brightness_noise, 30.0f}, {param::tone_curve, color::ToneCurve{{{0.0f, 0.1f}, {1.0f, 0.9f}}}}}});
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
        all.insert(info.id);
    EXPECT_EQ(save(A, "All", all), ErrorCode::InvalidValue);
    all.erase(param::spots);
    EXPECT_EQ(save(A, "All", all), ErrorCode::InvalidValue);
    all.erase(param::local_adjustments);
    ASSERT_FALSE(save(A, "All", all));
    const auto preset = presets.read("all");
    ASSERT_TRUE(preset) << preset.error().message;
    EXPECT_EQ(preset->preset, "All");
    EXPECT_EQ(*preset->state, *loaded(A).state());

    ASSERT_FALSE(save(A, "Shadows", {param::shadows}));
    EXPECT_EQ(text("Shadows.json"), "{\n  \"format_version\": 1,\n  \"settings\": {\n    \"shadows\": 20.0\n  }\n}\n");
    EXPECT_EQ(presets.read("Shadows").value().state->tone.shadows, 20.0f);
}

TEST_F(Presets, ApplyingIsOneNamedStepAndForManyPhotosOneGroup)
{
    change(A, {{{param::exposure, 1.0f}, {param::contrast, 10.0f}, {param::angle, 2.0f}, {param::temperature, 4000.0f}}});
    ASSERT_FALSE(save(A, "Warm evening", core::usualPresetSettings()));
    Outcome outcome;
    core::applyPreset(*workspace, B, "Warm evening", Actor::User, outcome.done());
    settle();
    ASSERT_TRUE(outcome.succeeded());
    const core::HistoryEntry & step = loaded(B).history().current();
    EXPECT_EQ(loaded(B).history().position(), 1u);
    EXPECT_EQ(step.label, "Preset: Warm evening");
    EXPECT_EQ(core::presetOf(step.label), "Warm evening");
    EXPECT_EQ(step.action, core::Action(Operation::ApplyPreset));
    EXPECT_EQ(step.state->tone.contrast, 10.0f);
    EXPECT_EQ(step.state->framing.angle, 0.0f);
    EXPECT_FALSE(step.state->white_balance.custom);

    setExposure(B, 3.0f);
    uint64_t job = 0;
    core::startPreset(*workspace, "Warm evening", {B, C}, Actor::User, [&](const auto & number) { job = number.value(); });
    settle();
    EXPECT_EQ(loaded(C).state()->tone.exposure, 1.0f);
    EXPECT_TRUE(core::startUndo(*workspace, workspace->jobs().find(job)->group));
    settle();
    EXPECT_EQ(loaded(B).state()->tone.exposure, 3.0f);
    EXPECT_EQ(loaded(C).state()->tone.exposure, 0.0f);
}

TEST_F(Presets, NothingIsReplacedUnlessThatIsAsked)
{
    ASSERT_FALSE(save(A, "One", {param::exposure}));
    ASSERT_FALSE(save(A, "Two", {param::contrast}));
    const std::string one = text("One.json");
    EXPECT_EQ(save(A, "ONE", {param::contrast}), ErrorCode::AlreadyExists);
    EXPECT_EQ(presets.rename("Two", "one").error().code, ErrorCode::AlreadyExists);
    EXPECT_EQ(text("One.json"), one);
    EXPECT_FALSE(save(A, "ONE", {param::contrast}, true));
    EXPECT_NE(text("One.json"), one);
    EXPECT_EQ(presets.list().value().presets.size(), 2u);

    for (const char * name : {"", "a/b", "..", "CON", "x."})
        EXPECT_EQ(save(A, name, {param::contrast}), ErrorCode::InvalidValue) << name;
    EXPECT_EQ(save(A, "Nothing", {}), ErrorCode::InvalidValue);
    EXPECT_EQ(presets.remove("Three").error().code, ErrorCode::NotFound);
}

TEST_F(Presets, DamagedAndNewerFilesAreLeftOutAndUnknownFieldsStay)
{
    files->files[PRESETS / "Good.json"] =
        R"({"format_version":1,"note":"mine","settings":{"exposure":1,"future":[1]}})";
    files->files[PRESETS / "Cut.json"] = R"({"format_version":1,"settings":{"expo)";
    files->files[PRESETS / "Far.json"] = R"({"format_version":1,"settings":{"exposure":99}})";
    files->files[PRESETS / "Newer.json"] = R"({"format_version":2,"settings":{"exposure":1}})";
    files->files[PRESETS / "Rest.json.tmp"] = "x";
    const core::PresetList list = presets.list().value();
    ASSERT_EQ(list.presets.size(), 1u);
    EXPECT_EQ(list.presets.front().settings, std::set{param::exposure});
    ASSERT_EQ(list.unreadable.size(), 3u);
    EXPECT_EQ(list.unreadable.back().error.code, ErrorCode::Unsupported);
    EXPECT_TRUE(presets.rename("good", "Better"));
    EXPECT_TRUE(text("Better.json").contains("\"note\":\"mine\"") && text("Better.json").contains("future"));
    EXPECT_FALSE(files->files.contains(PRESETS / "Good.json"));
}
