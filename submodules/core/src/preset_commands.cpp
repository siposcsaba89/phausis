#include "preset_commands.h"

#include <string>
#include <utility>
#include "arguments.h"
#include "core/param_list.h"
#include "core/photo_changes.h"
#include "core/presets.h"
#include "import_commands.h"
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_TEXT = 200;

ArgumentInfo nameArgument(std::string description = "Name of the preset, from list_presets")
{
    return {"name", std::move(description)};
}

Value describe(const PresetList & list)
{
    Value::List presets, unreadable;
    for (const CopiedSettings & preset : list.presets)
    {
        Value::Object settings;
        for (const model::ParamId id : preset.settings)
            if (const auto value = storedValue(*preset.state, id))
                settings.push_back({std::string(findParam(id)->name), toValue(*value)});
        presets.push_back(Value::Object{{"name", safeText(preset.preset, MAX_TEXT)}, {"settings", std::move(settings)}});
    }
    for (const UnreadablePreset & preset : list.unreadable)
        unreadable.push_back(Value::Object{{"name", safeText(preset.name, MAX_TEXT)},
            {"reason", safeError(preset.error).message}});
    return Value::Object{{"presets", std::move(presets)}, {"unreadable", std::move(unreadable)}};
}

std::function<void(model::Result<void>)> withName(CallDone done, std::string name)
{
    return [done = std::move(done), name = std::move(name)](const model::Result<void> & result) {
        if (done)
            done(result.transform([&] { return Value(Value::Object{{"name", name}}); }).transform_error(safeError));
    };
}

std::set<model::ParamId> chosenSettings(const Arguments & arguments)
{
    return arguments.has("settings") ? arguments.settings("settings") : usualPresetSettings();
}

ArgumentInfo optionalSettings()
{
    ArgumentInfo settings = settingsArgument("settings", "Names of the settings. Any of the three for white balance stands for "
        "all. Without it all but the crop, the angle, the turn and the white balance, which belong to one photo. Spots are not possible.");
    settings.required = false;
    return settings;
}
}

std::vector<CommandInfo> presetCommands()
{
    return {
        {"list_presets", "The presets, which are named settings for any photo, with their values. A file that cannot be read is in "
            "unreadable.", {},
            [](Workspace & workspace, const Value::Object &, Origin, CallDone done) {
                listPresets(workspace, [done = std::move(done)](const model::Result<PresetList> & list) {
                    if (done)
                        done(list.transform(describe).transform_error(safeError));
                });
            }, true},
        {"save_preset", "Saves settings a photo has now as a preset with a name. It fails when there is one with this name already, "
            "unless replace is true.",
            {photoArgument("photo", "Full path of the photo"), nameArgument("Name of the preset, allowed as a file name"),
             optionalSettings(), {"replace", "Replace the preset with this name. Without it false.", ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                savePreset(workspace, arguments.photo("photo"), arguments.text("name"), chosenSettings(arguments),
                    arguments.has("replace") && arguments.boolean("replace"), withName(std::move(done), arguments.text("name")));
            }, false, true},
        {"apply_preset", "Gives a photo the settings of a preset in one step and keeps the others. A profile is skipped when the "
            "preset comes from another camera.",
            {photoArgument("photo", "Full path of the photo"), nameArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                applyPreset(workspace, arguments.photo("photo"), arguments.text("name"), origin, withCopied(std::move(done)));
            }},
        {"apply_preset_many", "Starts to give many photos the settings of a preset, as apply_preset does for one, and returns the "
            "job. See job_status. undo_group takes everything back.",
            {photosArgument("photos", "Full paths of the photos"), nameArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                startPreset(workspace, arguments.text("name"), arguments.photos("photos"), origin.actor,
                    [&workspace, done = std::move(done)](const model::Result<uint64_t> & job) {
                        if (done)
                            done(job.transform([&](uint64_t number) { return describeJob(*workspace.jobs().find(number)); })
                                .transform_error(safeError));
                    });
            }, false, false, true},
        {"rename_preset", "Gives a preset another name. It fails when there is one with the new name already.",
            {nameArgument(), {"new_name", "New name, allowed as a file name"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                renamePreset(workspace, arguments.text("name"), arguments.text("new_name"),
                    withName(std::move(done), arguments.text("new_name")));
            }},
        {"delete_preset", "Deletes a preset for good. Photos that got its settings keep them.", {nameArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const std::string name = Arguments(values).text("name");
                deletePreset(workspace, name, withName(std::move(done), name));
            }, false, true},
    };
}
}
