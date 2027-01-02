#include "parity_support.h"
#include <array>
#include <cmath>
#include <limits>
#include <core/edit_rules.h>

namespace
{
using core::Value;

const std::string PHOTO = testPath("D:/photos/a.CR2"), OTHER = testPath("D:/photos/b.CR2");
/// They change files or jobs, but no edit.
const std::set<std::string_view> CHANGE_NO_EDIT = {"export_start", "job_cancel", "move_photos", "rename_photo",
    "rename_photos", "recycle_photos", "move_paired_jpegs", "create_folder", "delete_empty_folder",
    "import_photos", "read_collection", "mark_days_imported", "measure_sharpness", "save_preset", "rename_preset", "delete_preset",
    "use_look", "rename_look", "delete_look", "import_look", "export_look", "learn_look"};
const double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();
const double ENDLESS = std::numeric_limits<double>::infinity();

const Value::Object & object(const Value & value)
{
    return std::get<Value::Object>(value.data);
}

const Value::List & list(const Value & value)
{
    return std::get<Value::List>(value.data);
}

const std::string & text(const Value & value)
{
    return std::get<std::string>(value.data);
}

Value curve(std::vector<std::pair<Value, Value>> points)
{
    Value::List result;
    for (auto & [x, y] : points)
        result.push_back(Value::Object{{"x", std::move(x)}, {"y", std::move(y)}});
    return result;
}

class CommandList : public WorkspaceTest
{
protected:
    /// Answers waiting probes with the as-shot neutral.
    void settleAll()
    {
        settle();
        while (!renderer->probes.empty())
        {
            const auto probe = std::move(renderer->probes.front());
            renderer->probes.erase(renderer->probes.begin());
            probe.done(Eigen::Vector3f(0.6f, 1.0f, 0.5f));
            settle();
        }
    }

    model::Result<Value> call(std::string_view command, const Value::Object & arguments)
    {
        std::optional<model::Result<Value>> result;
        int calls = 0;
        core::run(*workspace, command, arguments, Actor::Ai, [&](model::Result<Value> r) {
            ++calls;
            result = std::move(r);
        });
        EXPECT_EQ(calls, 0) << "completions come only from runPending";
        settleAll();
        EXPECT_EQ(calls, 1);
        return result.value();
    }

    Value get(std::string_view command, const Value::Object & arguments = {{"photo", PHOTO}})
    {
        auto result = call(command, arguments);
        EXPECT_TRUE(result) << result.error().message;
        return result.value_or(Value());
    }

    void expectError(std::string_view command, const Value::Object & arguments, const std::string & part,
        ErrorCode code = ErrorCode::InvalidValue)
    {
        const PhotoEdits before = editsOf(loaded(A));
        const auto result = call(command, arguments);
        ASSERT_FALSE(result) << command << ": " << part;
        EXPECT_EQ(result.error().code, code) << result.error().message;
        EXPECT_NE(result.error().message.find(part), std::string::npos) << result.error().message;
        EXPECT_EQ(editsOf(loaded(A)), before);
    }

    void expectBadParam(const std::string & name, Value value, const std::string & part)
    {
        expectError("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"shadows", 50}, {name, value}}}}, part);
    }

    int64_t revision()
    {
        return static_cast<int64_t>(loaded(A).revision());
    }
};
}

TEST_F(CommandList, NamesAreUniqueAndEverythingIsDescribed)
{
    std::set<std::string_view> names;
    const std::function<void(const core::ArgumentInfo &)> check = [&](const core::ArgumentInfo & argument) {
        EXPECT_EQ(argument.type == core::ArgumentType::List || argument.type == core::ArgumentType::Object,
                  !argument.content.empty()) << argument.name;
        for (const core::ArgumentInfo & content : argument.content)
            check(content);
    };
    for (const core::CommandInfo & command : core::commandList())
    {
        EXPECT_TRUE(names.insert(command.name).second) << command.name;
        EXPECT_FALSE(command.description.empty());
        EXPECT_NE(command.handler, nullptr);
        for (const core::ArgumentInfo & argument : command.arguments)
        {
            EXPECT_FALSE(argument.name.empty() || argument.description.empty()) << command.name;
            check(argument);
        }
    }
    EXPECT_EQ(names, (std::set<std::string_view>{"get_photo_info", "list_params", "get_edit", "set_params",
        "reset_params", "set_tone_curve", "set_profile", "list_profiles", "set_white_balance_from_point", "set_crop", "undo", "redo",
        "list_spots", "add_spot", "change_spot", "remove_spot",
        "list_local_adjustments", "add_linear_gradient", "add_radial_gradient", "change_local_adjustment", "remove_local_adjustment",
        "get_history", "go_to_history", "copy_settings", "list_photos", "list_folders", "render_preview", "export_start", "job_status", "job_cancel",
        "auto_white_balance", "copy_settings_many", "set_params_many", "reset_params_many", "auto_white_balance_many",
        "rate_photos", "undo_group", "redo_group", "move_photos", "rename_photo", "preview_rename_photos",
        "rename_photos", "recycle_photos", "list_paired_jpegs",
        "move_paired_jpegs", "create_folder", "delete_empty_folder", "list_import_sources", "list_new_photos", "preview_new_photos", "import_photos",
        "read_collection", "mark_days_imported", "find_photos", "measure_sharpness", "list_presets", "save_preset", "apply_preset", "apply_preset_many",
        "rename_preset", "delete_preset",
        "list_looks", "use_look", "rename_look", "delete_look", "import_look", "export_look", "learn_look",
        "check_look_photos"}));
    EXPECT_TRUE(core::findCommand("export_start")->long_running && core::findCommand("export_start")->destructive);
}

TEST_F(CommandList, EveryCommandRunsByName)
{
    const std::map<std::string_view, Value::Object> examples = {
        {"get_photo_info", {{"photo", PHOTO}}},
        {"list_params", {}},
        {"get_edit", {{"photo", PHOTO}}},
        {"set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 0.7}}}}},
        {"reset_params", {{"photo", PHOTO}, {"params", Value::List{"exposure"}}}},
        {"set_tone_curve", {{"photo", PHOTO}, {"points", curve({{0, 0.1}, {1, 0.9}})}}},
        {"set_profile", {{"photo", PHOTO}, {"profile", "Neutral look@1"}}},
        {"list_profiles", {{"photo", PHOTO}}},
        {"set_white_balance_from_point",
            {{"photo", PHOTO}, {"revision", revision()}, {"x", 0.5}, {"y", 0.5}, {"radius", 0.01}}},
        {"auto_white_balance", {{"photo", PHOTO}}},
        {"set_crop", {{"photo", PHOTO}, {"revision", revision()}, {"x", 0.5}, {"y", 0}, {"width", 0.5}, {"height", 1}}},
        {"list_spots", {{"photo", PHOTO}}},
        {"add_spot", {{"photo", PHOTO}, {"x", 0.5}, {"y", 0.4}, {"radius", 0.01}}},
        {"change_spot", {{"photo", PHOTO}, {"index", 0}, {"x", 0.3}, {"y", 0.4}}},
        {"remove_spot", {{"photo", PHOTO}, {"index", 0}}},
        {"list_local_adjustments", {{"photo", PHOTO}}},
        {"add_linear_gradient", {{"photo", PHOTO}, {"start_x", 0.5}, {"start_y", 0}, {"end_x", 0.5}, {"end_y", 0.4}, {"exposure", -1}}},
        {"add_radial_gradient", {{"photo", PHOTO}, {"x", 0.5}, {"y", 0.4}, {"radius_x", 0.1}, {"radius_y", 0.2}}},
        {"change_local_adjustment", {{"photo", PHOTO}, {"index", 1}, {"feather", 0.1}, {"shadows", 30}}},
        {"remove_local_adjustment", {{"photo", PHOTO}, {"index", 0}}},
        {"undo", {{"photo", PHOTO}}},
        {"redo", {{"photo", PHOTO}}},
        {"get_history", {{"photo", PHOTO}}},
        {"go_to_history", {{"photo", PHOTO}, {"position", 0}}},
        {"copy_settings", {{"from", PHOTO}, {"to", OTHER}, {"settings", Value::List{"exposure", "tint"}}}},
        {"list_photos", {{"folder", testPath("D:/photos")}}},
        {"list_folders", {{"folder", testPath("D:/photos")}}},
        {"render_preview", {{"photo", PHOTO}, {"longest_side", 800}}},
        {"export_start", {{"photos", Value::List{PHOTO}}, {"folder", testPath("D:/exports")}}},
        {"copy_settings_many", {{"from", OTHER}, {"photos", Value::List{PHOTO}}, {"settings", Value::List{"exposure"}}}},
        {"set_params_many", {{"photos", Value::List{PHOTO}}, {"params", Value::Object{{"exposure", 4}}}}},
        {"reset_params_many", {{"photos", Value::List{PHOTO}}, {"params", Value::List{"exposure"}}}},
        {"auto_white_balance_many", {{"photos", Value::List{PHOTO}}}},
        {"rate_photos", {{"photos", Value::List{PHOTO}}, {"rating", 3}}},
        {"move_photos", {{"photos", Value::List{testPath("D:/photos/c.CR2")}}, {"folder", testPath("D:/other")}}},
        {"rename_photo", {{"photo", OTHER}, {"name", "x"}}},
        {"preview_rename_photos", {{"photos", Value::List{testPath("D:/photos/x.CR2")}}, {"date", false}, {"place", "y"}, {"number", "none"}}},
        {"rename_photos", {{"photos", Value::List{testPath("D:/photos/x.CR2")}}, {"date", false}, {"place", "y"}, {"number", "none"}}},
        {"recycle_photos", {{"photos", Value::List{testPath("D:/photos/c.CR2")}}}},
        {"list_paired_jpegs", {{"folder", testPath("D:/photos")}, {"subfolders", true}}},
        {"move_paired_jpegs", {{"jpegs", Value::List{testPath("D:/photos/a.jpg")}}}},
        {"create_folder", {{"folder", testPath("D:/photos")}, {"name", "new"}}},
        {"delete_empty_folder", {{"folder", testPath("D:/photos/new")}}},
        {"list_import_sources", {}},
        {"list_new_photos", {{"source", testPath("D:/photos")}, {"folder", testPath("D:/other")}}},
        {"preview_new_photos", {{"source", testPath("D:/photos")}, {"photos", Value::List{PHOTO}}}},
        {"import_photos", {{"source", testPath("D:/photos")}, {"folder", testPath("D:/other")}}},
        {"read_collection", {{"folder", testPath("D:/photos")}}},
        {"mark_days_imported", {{"source", testPath("D:/photos")}, {"days", Value::List{"2020-08-01"}}}},
        {"find_photos", {{"folder", testPath("D:/photos")}, {"min_iso", 100}}},
        {"measure_sharpness", {{"photos", Value::List{PHOTO}}}},
        {"list_presets", {}},
        {"save_preset", {{"photo", PHOTO}, {"name", "Soft"}}},
        {"apply_preset", {{"photo", PHOTO}, {"name", "soft"}}},
        {"apply_preset_many", {{"photos", Value::List{PHOTO}}, {"name", "Soft"}}},
        {"rename_preset", {{"name", "Soft"}, {"new_name", "Hard"}}},
        {"delete_preset", {{"name", "Hard"}}},
        {"list_looks", {}},
        {"use_look", {{"id", "Mine #0@1"}}},
        {"rename_look", {{"id", "Mine #0@1"}, {"label", "Soft"}}},
        {"delete_look", {{"id", "Mine #0@1"}}},
        {"import_look", {{"file", testPath("D:/photos/look.json")}}},
        {"export_look", {{"id", "Mine #0@1"}, {"folder", testPath("D:/other")}}},
        {"check_look_photos", {{"photos", Value::List{PHOTO}}}},
        {"learn_look", {{"photos", Value::List{PHOTO}}}},
        {"job_status", {{"job", 1}}},
        {"job_cancel", {{"job", 1}}},
    };
    ASSERT_TRUE(looks->add({.cameras = {"Canon EOS 77D"}}));
    for (const core::CommandInfo & command : core::commandList())
    {
        SCOPED_TRACE(command.name);
        const bool copies = command.name == "copy_settings";
        if (copies)
            setExposure(A, 3.0f);
        if (command.name.starts_with("apply_preset"))
            setExposure(A, -4.0f);
        if (command.name == "copy_settings_many")
            setExposure(B, 2.0f);
        Value::Object arguments;
        if (command.name == "undo_group" || command.name == "redo_group")
        {
            setExposure(A, 5.0f);
            const Value job = get("reset_params_many", {{"photos", Value::List{PHOTO}}, {"params", Value::List{"exposure"}}});
            arguments = {{"group", *job.find("group")}};
            if (command.name == "redo_group")
                get("undo_group", arguments);
        }
        else
            arguments = examples.at(command.name);
        if (command.name.ends_with("_spot") || command.name.ends_with("_gradient") || command.name.ends_with("_local_adjustment"))
            arguments.push_back({"revision", revision()});
        const PhotoEdits before = editsOf(loaded(copies ? B : A));
        const auto result = call(command.name, arguments);
        ASSERT_TRUE(result) << result.error().message;
        const Value * changed = result->find("changed");
        const bool changes_edit = !command.read_only && !CHANGE_NO_EDIT.contains(command.name);
        EXPECT_EQ(changed != nullptr, changes_edit && !command.long_running);
        EXPECT_EQ(result->find("job") != nullptr, command.long_running || command.name.starts_with("job_"));
        if (changed)
            EXPECT_EQ(*changed, Value(true));
        EXPECT_EQ(editsOf(loaded(copies ? B : A)) != before, changes_edit);
    }
}

TEST_F(CommandList, SameScriptAsWithTheFunctionsGivesTheSameEdits)
{
    const auto settle_all = [this] { settleAll(); };
    const auto revision_of = [this](const model::PhotoId & photo) { return loaded(photo).revision(); };
    const auto group_of = [this](uint64_t job) { return workspace->jobs().find(job)->group; };
    FunctionClient functions(*workspace);
    runParityScript(functions, settle_all, revision_of, group_of);
    const PhotoEdits a = editsOf(loaded(A)), b = editsOf(loaded(B)), c = editsOf(loaded(C));
    EXPECT_EQ(a.mark, (core::Mark{4, core::Flag::Picked}));
    EXPECT_EQ(c.mark, a.mark);
    EXPECT_GT(a.history.size(), 2u);
    EXPECT_GT(b.history.size(), 2u);

    files->files.erase(editOf(A));
    files->files.erase(editOf(B));
    files->files.erase(editOf(C));
    start();
    NamedClient named([this](const std::string & command, const Value::Object & arguments) {
        core::run(*workspace, command, arguments, Actor::Ai,
            [](const auto & result) { EXPECT_TRUE(result) << result.error().message; });
    });
    runParityScript(named, settle_all, revision_of, group_of);
    EXPECT_EQ(editsOf(loaded(A)), a);
    EXPECT_EQ(editsOf(loaded(B)), b);
    EXPECT_EQ(editsOf(loaded(C)), c);

    std::set<std::string> changing;
    for (const core::CommandInfo & command : core::commandList())
        if (!command.read_only && !CHANGE_NO_EDIT.contains(command.name))
            changing.insert(std::string(command.name));
    EXPECT_EQ(named.used, changing);
}

TEST_F(CommandList, ListParamsComesFromTheParameterList)
{
    const Value result = get("list_params", {});
    const Value::List & params = list(*result.find("params"));
    ASSERT_EQ(params.size(), core::paramList().size());
    const Value & temperature = params[size_t(param::temperature)], & exposure = params[size_t(param::exposure)];
    EXPECT_EQ(object(temperature), (Value::Object{{"name", "temperature"}, {"label", "Temperature"}, {"unit", "K"},
        {"type", "number"}, {"default_rule", "as_shot"}, {"min", 1700.0}, {"max", 50000.0}}));
    EXPECT_EQ(object(exposure), (Value::Object{{"name", "exposure"}, {"label", "Exposure"}, {"unit", "EV"},
        {"type", "number"}, {"default_rule", "fixed"}, {"default", 0.0}, {"min", -10.0}, {"max", 10.0},
        {"description", "stops of light, +1 doubles it and -1 halves it"}}));
}

TEST_F(CommandList, SchemaOfSetParamsHasEverySettingWithItsLimits)
{
    const core::ArgumentInfo & params = core::findCommand("set_params")->arguments[1];
    ASSERT_EQ(params.content.size(), core::paramList().size());
    for (size_t i = 0; i < params.content.size(); ++i)
    {
        const core::ArgumentInfo & argument = params.content[i];
        const core::ParamInfo & info = core::paramList()[i];
        EXPECT_EQ(argument.name, info.name);
        EXPECT_EQ(argument.param, info.id);
        EXPECT_FALSE(argument.required);
        if (const auto * range = std::get_if<core::NumberRange>(&info.limits))
        {
            EXPECT_EQ(argument.min, range->min);
            EXPECT_EQ(argument.max, range->max);
        }
        if (const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits))
            EXPECT_EQ(argument.allowed, *names);
    }
}

TEST_F(CommandList, WhatGetEditReturnsCanBeSetAgain)
{
    const Value as_shot = get("get_edit");
    EXPECT_EQ(as_shot.find("settings")->find("temperature"), nullptr);
    EXPECT_NE(as_shot.find("calculated")->find("temperature"), nullptr);

    get("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 0.7f}, {"shadows", 1.0f / 3.0f},
        {"temperature", 4321.123f}, {"tone_curve", curve({{0.0f, 0.1f}, {0.33333334f, 0.4f}, {1.0f, 0.9f}})}}}});
    const Value custom = get("get_edit");
    EXPECT_EQ(*custom.find("settings")->find("exposure"), Value(0.7));

    const model::EditState state = *loaded(A).state();
    for (const Value * edit : {&custom, &as_shot, &custom})
        get("set_params", {{"photo", PHOTO}, {"params", *edit->find("settings")}});
    EXPECT_EQ(*loaded(A).state(), state);
    EXPECT_EQ(*get("get_edit").find("settings"), *custom.find("settings"));
}

TEST_F(CommandList, PickedValuesOutsideTheLimitsCanBeSentBackWithOtherChanges)
{
    core::setWhiteBalanceFromPoint(*workspace, A, loaded(A).revision(), {0.5f, 0.5f}, 0.1f, Actor::User, nullptr);
    settle();
    renderer->probes.at(0).done(Eigen::Vector3f(0.2f, 1.0f, 0.2f));
    renderer->probes.clear();
    settle();
    const model::WhiteBalance picked = loaded(A).state()->white_balance;
    ASSERT_GT(std::abs(picked.custom.value().tint), 100.0f);
    Value::Object settings = object(*get("get_edit").find("settings"));
    for (auto & [name, value] : settings)
        if (name == "exposure")
            value = 1.5;
    get("set_params", {{"photo", PHOTO}, {"params", settings}});
    EXPECT_EQ(loaded(A).state()->white_balance, picked);
    EXPECT_EQ(loaded(A).state()->tone.exposure, 1.5f);
}

TEST_F(CommandList, WholeNumbersAndDoublesAreBothAccepted)
{
    get("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 2}}}});
    EXPECT_EQ(loaded(A).state()->tone.exposure, 2.0f);
    get("go_to_history", {{"photo", PHOTO}, {"position", 0.0}});
    EXPECT_EQ(loaded(A).history().position(), 0u);
}

TEST_F(CommandList, HistoryNamesTheChangesAndWhoMadeThem)
{
    get("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 1}}}});
    get("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 2}, {"shadows", 3}}}});
    setExposure(A, 3.0f);
    get("undo");
    const Value history = get("get_history");
    EXPECT_EQ(*history.find("position"), Value(2));
    std::vector<std::array<std::string, 3>> entries;
    for (const Value & entry : list(*history.find("entries")))
        entries.push_back({text(*entry.find("action")), text(*entry.find("label")), text(*entry.find("actor"))});
    EXPECT_EQ(entries, (std::vector<std::array<std::string, 3>>{
        {"original", "Original", "program"}, {"set:exposure", "Exposure", "ai"},
        {"set_several", "Several settings", "ai"}, {"set:exposure", "Exposure", "user"}}));
}

TEST_F(CommandList, ChangesOfOneGroupShareItsNumberAlsoAfterLoading)
{
    const core::GroupId group = core::randomGroupId();
    for (const std::string & photo : {PHOTO, OTHER})
        core::run(*workspace, "set_params", {{"photo", photo}, {"params", Value::Object{{"exposure", 1}}}},
            {Actor::User, group}, nullptr);
    waitForSave();
    start();
    EXPECT_EQ(loaded(A).history().current().group, group);
    EXPECT_EQ(loaded(B).history().current().group, group);
    const Value history = get("get_history");
    const Value::List & entries = list(*history.find("entries"));
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(*entries[0].find("group"), Value());
    EXPECT_EQ(text(*entries[1].find("group")).size(), 16u);
}

TEST_F(CommandList, CopyReportsWhatWasSkipped)
{
    source->photos[B].metadata.model = "ILCE-7M3";
    get("set_params", {{"photo", PHOTO}, {"params", Value::Object{{"exposure", 1}}}});
    const Value result = get("copy_settings",
        {{"from", PHOTO}, {"to", OTHER}, {"settings", Value::List{"exposure", "profile", "exposure"}}});
    EXPECT_EQ(*result.find("changed"), Value(true));
    ASSERT_EQ(list(*result.find("skipped")).size(), 1u);
    EXPECT_EQ(list(*result.find("skipped"))[0], Value("profile"));
    get("copy_settings", {{"from", PHOTO}, {"to", PHOTO}, {"settings", Value::List{"exposure"}}});
}

TEST_F(CommandList, WrongNamesAndMissingArgumentsAreNamed)
{
    expectError("export_all", {{"photo", PHOTO}}, "export_all", ErrorCode::NotFound);
    expectError("export_start", {{"photos", Value::List{PHOTO}}, {"folder", testPath("D:/exports")}, {"colours", "prophoto"}}, "ProPhoto RGB needs");
    expectError("export_start", {{"photos", Value::List{}}, {"folder", testPath("D:/exports")}}, "photos needs");
    expectError("export_start", {{"photos", Value::List{"a.CR2"}}, {"folder", testPath("D:/exports")}}, "photos[0] must be the full");
    expectError("export_start", {{"photos", Value::List{PHOTO}}, {"folder", "exports"}}, "folder must be the full");
    expectError("export_start", {{"photos", Value::List{PHOTO}}, {"folder", testPath("D:/exports")}, {"replace", 1}}, "true or false");
    expectError("render_preview", {{"photo", PHOTO}, {"longest_side", 800}, {"region", Value::Object{{"x", 0}}}},
        "region.y is missing");
    expectError("job_status", {{"job", 7}}, "no job 7", ErrorCode::NotFound);
    expectError("", {}, "no command", ErrorCode::NotFound);
    expectError("undo", {}, "photo is missing");
    expectError("undo", {{"photo", PHOTO}, {"steps", 2}}, "steps");
    expectError("undo", {{"photo", PHOTO}, {"photo", OTHER}}, "photo is given twice");
    expectError("list_params", {{"photo", PHOTO}}, "photo");
    expectError("set_params", {{"photo", PHOTO}}, "params is missing");
    expectError("reset_params", {{"photo", PHOTO}, {"params", Value::List{}}}, "params");
    expectError("reset_params", {{"photo", PHOTO}, {"params", Value::List{"exposure", "Exposure"}}}, "params[1]");
    expectError("copy_settings", {{"from", PHOTO}, {"to", OTHER}, {"settings", Value::List{"masks"}}}, "settings[0]");
    expectError("copy_settings", {{"from", PHOTO}, {"settings", Value::List{"tint"}}}, "to is missing");
    expectBadParam("glow", 1, "params.glow");
    expectBadParam("shadows", 1, "params.shadows is given twice");
}

TEST_F(CommandList, WrongTypesAreNamed)
{
    expectError("undo", {{"photo", 5}}, "photo must be a text");
    expectError("undo", {{"photo", Value()}}, "photo must be a text");
    expectError("undo", {{"photo", "a.CR2"}}, "photo must be the full path");
    expectError("undo", {{"photo", ""}}, "photo must be the full path");
    expectError("undo", {{"photo", testPath("D:/photos/")}}, "photo must be the full path");
    expectError("undo", {{"photo", testPath(std::string_view("D:/photos/a.CR2\0.jpg", 20))}}, "photo must not contain control");
    expectError("set_params", {{"photo", PHOTO}, {"params", 1}}, "params must be an object");
    expectError("reset_params", {{"photo", PHOTO}, {"params", "exposure"}}, "params must be a list");
    expectBadParam("exposure", "1.0", "params.exposure must be a number");
    expectBadParam("exposure", true, "params.exposure must be a number");
    expectBadParam("exposure", Value(), "params.exposure must be a number");
    expectBadParam("profile", 1, "params.profile must be a text");
    expectBadParam("profile", "Neutral look", "profile");
    expectBadParam("white_balance_mode", "auto", "white_balance_mode must be one of");
    expectBadParam("tone_curve", Value::List{0, 1}, "params.tone_curve[0] must be an object");
    expectError("set_tone_curve", {{"photo", PHOTO}, {"points", curve({{0, 0}, {"1", 1}})}}, "points[1].x");
    expectError("set_tone_curve", {{"photo", PHOTO}, {"points", curve({{0, 0}})}}, "two points");
    expectError("go_to_history", {{"photo", PHOTO}, {"position", 0.5}}, "position must be a whole number");
    expectError("go_to_history", {{"photo", PHOTO}, {"position", -1}}, "position must be at least 0");
    expectError("go_to_history", {{"photo", PHOTO}, {"position", 7}}, "position 7");
}

TEST_F(CommandList, NumbersThatAreNotFiniteOrTooLargeAreRejected)
{
    for (const double bad : {NOT_A_NUMBER, ENDLESS, -ENDLESS, 1e300, -1e300, 1e39, 10.1})
    {
        expectBadParam("exposure", bad, "exposure must be from -10 to 10");
        expectError("set_tone_curve", {{"photo", PHOTO}, {"points", curve({{0, 0}, {1, bad}})}}, "points[1].y");
        expectError("set_white_balance_from_point",
            {{"photo", PHOTO}, {"revision", revision()}, {"x", bad}, {"y", 0.5}, {"radius", 0.1}}, "x must be");
        expectError("go_to_history", {{"photo", PHOTO}, {"position", bad}}, "position");
    }
    for (const int64_t bad : {std::numeric_limits<int64_t>::max(), std::numeric_limits<int64_t>::min()})
    {
        expectBadParam("temperature", bad, "temperature must be from 1700 to 50000");
        expectError("go_to_history", {{"photo", PHOTO}, {"position", bad}}, "position");
    }
    for (const double bad : {0.0, 1e-300})
        expectError("set_white_balance_from_point",
            {{"photo", PHOTO}, {"revision", revision()}, {"x", 0.5}, {"y", 0.5}, {"radius", bad}}, "radius");
    expectError("set_white_balance_from_point",
        {{"photo", PHOTO}, {"revision", 1}, {"x", 0.5}, {"y", 0.5}, {"radius", 0.1}}, "changed",
        ErrorCode::StaleRevision);
}

TEST_F(CommandList, ConflictingWhiteBalanceIsRejected)
{
    for (const char * name : {"temperature", "tint"})
    {
        const double value = name == std::string("tint") ? 5.0 : 5000.0;
        expectError("set_params", {{"photo", PHOTO}, {"params", Value::Object{
            {"exposure", 1}, {"white_balance_mode", "as_shot"}, {name, value}}}}, "white_balance_mode");
    }
}

TEST_F(CommandList, InvalidUtf8IsRejectedAndNeverRepeated)
{
    for (const std::string bad : {"\xff", "\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82"})
    {
        const std::pair<std::string, Value::Object> calls[] = {
            {"undo" + bad, {{"photo", PHOTO}}},
            {"undo", {{"photo", testPath("D:/photos/") + bad}}},
            {"undo", {{"photo", PHOTO}, {bad, 1}}},
            {"set_profile", {{"photo", PHOTO}, {"profile", bad + "@1"}}},
            {"set_params", {{"photo", PHOTO}, {"params", Value::Object{{bad, 1}}}}},
            {"reset_params", {{"photo", PHOTO}, {"params", Value::List{bad}}}},
        };
        for (const auto & [command, arguments] : calls)
        {
            const auto result = call(command, arguments);
            ASSERT_FALSE(result);
            EXPECT_EQ(result.error().message.find(bad), std::string::npos) << result.error().message;
        }
    }
    const model::PhotoId photo{fs::path(testPath("D:/photos")) / fs::path(u8"Árvíztűrő 照片.CR2")};
    addPhoto(photo);
    EXPECT_EQ(text(*get("get_photo_info", {{"photo", core::toUtf8(photo.path)}}).find("name")),
              core::toUtf8(photo.path.filename()));
}

TEST_F(CommandList, TextFromFilesIsLimitedAndCleaned)
{
    model::PhotoInfo & info = source->photos[A];
    info.metadata.lens = std::string(5000, 'x') + "end";
    info.metadata.make = "Ca\xffnon\n\x01";
    info.own_profiles[0].name = std::string(5000, 'y');
    files->files[editOf(A)] = R"({"format_version": 1, "position": 0, "history": [{"label": ")" +
        std::string(5000, 'z') + R"(", "actor": "user", "state": {"profile": ")" + std::string(5000, 'p') + "@1\"}}]}";
    const Value photo = get("get_photo_info");
    EXPECT_LT(text(*photo.find("lens")).size(), 210u);
    EXPECT_EQ(text(*photo.find("make")), "Ca\uFFFDnon  ");
    EXPECT_LT(text(*list(*get("get_history").find("entries"))[0].find("label")).size(), 210u);
    for (const Value profiles = get("list_profiles"); const Value & profile : list(*profiles.find("profiles")))
        EXPECT_LT(text(*profile.find("label")).size(), 210u);
    const Value edit = get("get_edit");
    EXPECT_LT(text(*edit.find("settings")->find("profile")).size(), 210u);
    EXPECT_EQ(*edit.find("profile_missing"), Value(true));
    const auto failed = call("undo", {{"photo", testPath("D:/photos/") + std::string(5000, 'n')}});
    ASSERT_FALSE(failed);
    EXPECT_LT(failed.error().message.size(), 1010u);
}

TEST_F(CommandList, AJpegIsOnlyShown)
{
    const model::PhotoId photo{testPath("D:/photos/lone.JPG")};
    model::PhotoInfo info = photoInfo();
    info.is_finished = true;
    info.sensor.size = {4, 2};
    info.sensor.linearization.active_area = color::Rect2i(0, 0, 4, 2);
    info.orientation = color::Orientation::Rotate90;
    addPhoto(photo, info);
    source->pictures[photo] = {{4, 2}, model::OutputFormat::Rgb8, std::vector(4 * 2 * 3, std::byte(255))};
    const Value::Object arguments{{"photo", testPath("D:/photos/lone.JPG")}};
    for (const Value & described : {get("get_photo_info", arguments), list(*get("list_photos", {{"folder", testPath("D:/photos")}}).find("photos")).back(),
             list(*get("find_photos", {{"folder", testPath("D:/photos")}, {"kind", "jpeg"}}).find("photos")).back()})
    {
        EXPECT_EQ(*described.find("kind"), Value("jpeg"));
        EXPECT_EQ(*described.find("editable"), Value(false));
    }
    EXPECT_EQ(*get("get_photo_info").find("editable"), Value(true));

    const Value preview = get("render_preview", {{"photo", testPath("D:/photos/lone.JPG")}, {"longest_side", 800}, {"region",
        Value::Object{{"x", 0.0}, {"y", 0.5}, {"width", 1.0}, {"height", 0.5}}}});
    EXPECT_EQ(*preview.find("width"), Value(2));
    EXPECT_EQ(*preview.find("height"), Value(2));
    EXPECT_EQ(*preview.find("clipped_share"), Value(1.0f));
    EXPECT_TRUE(renderer->requests.empty());

    for (const char * command : {"get_edit", "get_history", "list_profiles", "undo", "redo", "auto_white_balance"})
    {
        const auto result = call(command, arguments);
        ASSERT_FALSE(result) << command;
        EXPECT_NE(result.error().message.find("JPEG"), std::string::npos) << result.error().message;
    }
}

TEST_F(CommandList, ProfilesHaveTheirIdForSetProfile)
{
    const Value result = get("list_profiles");
    EXPECT_EQ(*result.find("current"), *result.find("default"));
    for (const Value & profile : list(*result.find("profiles")))
    {
        get("set_profile", {{"photo", PHOTO}, {"profile", *profile.find("id")}});
        EXPECT_EQ(color::toString(loaded(A).state()->profile), text(*profile.find("id")));
    }
}

TEST_F(CommandList, WaitsForItsPlaceAndReportsClosing)
{
    int calls = 0;
    core::run(*workspace, "undo", {{"photo", PHOTO}}, Actor::User, nullptr);
    core::run(*workspace, "undo", {}, Actor::User, nullptr);
    settle();
    workspace->close();
    for (const std::string & photo : {testPath("D:/photos/a.CR2"), std::string("bad")})
        core::run(*workspace, "undo", {{"photo", photo}}, Actor::User, [&](const auto & result) {
            EXPECT_EQ(result.error().code, ErrorCode::Cancelled);
            ++calls;
        });
    settle();
    EXPECT_EQ(calls, 2);
}
