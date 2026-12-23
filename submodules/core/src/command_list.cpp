#include "core/command_list.h"

#include <algorithm>
#include <format>
#include <memory>
#include <utility>
#include "arguments.h"
#include "core/commands.h"
#include "core/edit_rules.h"
#include "core/param_list.h"
#include "edit_format.h"
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_TEXT = 200;
const size_t MAX_MESSAGE = 1000;

using Convert = std::function<Value(const CommandResult &)>;

CommandDone withResult(CallDone done, Convert convert)
{
    return [done = std::move(done), convert = std::move(convert)](model::Result<CommandResult> result) {
        if (!done)
            return;
        if (result)
            done(convert(*result));
        else
            done(std::unexpected(model::Error{result.error().code, safeText(result.error().message, MAX_MESSAGE)}));
    };
}

Value::Object changeToObject(const CommandResult & result)
{
    return {{"changed", result.changed}, {"revision", result.revision}};
}

CommandDone withChange(CallDone done)
{
    return withResult(std::move(done), changeToObject);
}

Value copyToValue(const CommandResult & result)
{
    Value::List skipped;
    for (const model::ParamId id : result.skipped)
        skipped.push_back(findParam(id)->name);
    Value::Object object = changeToObject(result);
    object.push_back({"skipped", std::move(skipped)});
    return object;
}

void read(Workspace & workspace, model::PhotoId photo, Value (*describe)(const Document &), CallDone done)
{
    const auto value = std::make_shared<Value>();
    workspace.submit({std::move(photo)}, [describe, value](Command & command) {
        *value = describe(command.document());
        command.finish(CommandResult{false, command.document().revision()});
    }, withResult(std::move(done), [value](const CommandResult &) { return std::move(*value); }));
}

std::string labelOf(const model::EditPatch & patch)
{
    return patch.values.size() == 1 ? std::string(findParam(patch.values.begin()->first)->label) : "Several settings";
}

void applyPatch(Workspace & workspace, model::PhotoId photo, model::EditPatch patch, Origin origin, CallDone done)
{
    std::string label = labelOf(patch);
    apply(workspace, std::move(photo), std::move(patch), std::move(label), origin, withChange(std::move(done)));
}

Value safeValue(const model::ParamValue & value)
{
    const std::string * text = std::get_if<std::string>(&value);
    return text ? Value(safeText(*text, MAX_TEXT)) : toValue(value);
}

std::string_view nameOf(ParamType type)
{
    switch (type)
    {
    case ParamType::Number: return "number";
    case ParamType::Name: return "name";
    case ParamType::Profile: return "profile";
    case ParamType::Curve: return "curve";
    }
    std::unreachable();
}

std::string_view nameOf(DefaultRule rule)
{
    switch (rule)
    {
    case DefaultRule::Fixed: return "fixed";
    case DefaultRule::PhotoProfile: return "profile_of_photo";
    case DefaultRule::AsShot: return "as_shot";
    }
    std::unreachable();
}

Value describeParam(const ParamInfo & info)
{
    Value::Object result{{"name", info.name}, {"label", info.label}, {"unit", info.unit}, {"type", nameOf(info.type)},
                         {"default_rule", nameOf(info.default_rule)}};
    if (info.default_rule == DefaultRule::Fixed)
        result.push_back({"default", toValue(storedValue({}, info.id).value())});
    if (const auto * range = std::get_if<NumberRange>(&info.limits))
    {
        result.push_back({"min", range->min});
        result.push_back({"max", range->max});
    }
    if (const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits))
        result.push_back({"allowed", Value::List(names->begin(), names->end())});
    return result;
}

Value describePhoto(const Document & document)
{
    const model::Metadata & metadata = document.info().metadata;
    return Value::Object{
        {"name", safeText(toUtf8(document.photo().path.filename()), MAX_TEXT)},
        {"make", safeText(metadata.make, MAX_TEXT)},
        {"model", safeText(metadata.model, MAX_TEXT)},
        {"lens", safeText(metadata.lens, MAX_TEXT)},
        {"picture_style", metadata.picture_style ? Value(safeText(*metadata.picture_style, MAX_TEXT)) : Value()},
    };
}

Value describeEdit(const Document & document)
{
    const model::EditState & state = *document.state();
    Value::Object settings, calculated;
    for (const ParamInfo & info : paramList())
    {
        if (const auto stored = storedValue(state, info.id))
            settings.push_back({std::string(info.name), safeValue(*stored)});
        else
            calculated.push_back({std::string(info.name),
                toValue(currentValue(state, info.id, document.profiles()))});
    }
    return Value::Object{
        {"revision", document.revision()},
        {"settings", std::move(settings)},
        {"calculated", std::move(calculated)},
        {"read_only", document.isReadOnly()},
        {"profile_missing", document.isProfileMissing()},
    };
}

Value describeProfiles(const Document & document)
{
    Value::List profiles;
    for (const color::ProfileInfo & profile : document.profiles().list())
        profiles.push_back(Value::Object{
            {"id", safeText(color::toString(profile.id), MAX_TEXT)},
            {"label", safeText(profile.label, MAX_TEXT)},
            {"picture_style", profile.picture_style ? Value(safeText(*profile.picture_style, MAX_TEXT)) : Value()},
            {"provisional", profile.provisional},
            {"camera_default", profile.camera_default},
        });
    return Value::Object{
        {"profiles", std::move(profiles)},
        {"default", safeText(color::toString(document.profiles().defaultId()), MAX_TEXT)},
        {"current", safeText(color::toString(document.state()->profile), MAX_TEXT)},
    };
}

Value describeHistory(const Document & document)
{
    Value::List entries;
    for (const HistoryEntry & entry : document.history().entries())
        entries.push_back(Value::Object{
            {"position", entries.size()},
            {"label", safeText(entry.label, MAX_TEXT)},
            {"actor", toText(entry.actor)},
            {"group", entry.group == GroupId::None ? Value() : Value(toHex(static_cast<uint64_t>(entry.group)))},
        });
    return Value::Object{{"position", document.history().position()}, {"entries", std::move(entries)}};
}

ArgumentInfo onePhoto()
{
    return photoArgument("photo", "Full path of the photo");
}

template <Value (*describe)(const Document &)>
void readHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    read(workspace, Arguments(arguments).photo("photo"), describe, std::move(done));
}

template <void (*step)(Workspace &, model::PhotoId, CommandDone)>
void stepHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    step(workspace, Arguments(arguments).photo("photo"), withChange(std::move(done)));
}

std::vector<CommandInfo> describeAll()
{
    return {
        {"get_photo_info", "Camera, lens and picture style of a photo", {onePhoto()}, readHandler<describePhoto>, true},
        {"list_params", "All settings with their type, limits and default", {},
            [](Workspace & workspace, const Value::Object &, Origin, CallDone done) {
                workspace.submit({}, [](Command & command) { command.finish(CommandResult()); },
                    withResult(std::move(done), [](const CommandResult &) {
                        Value::List params;
                        for (const ParamInfo & info : paramList())
                            params.push_back(describeParam(info));
                        return Value(Value::Object{{"params", std::move(params)}});
                    }));
            }, true},
        {"get_edit", "Current settings of a photo. Calculated holds the white balance while it is as shot.",
            {onePhoto()}, readHandler<describeEdit>, true},
        {"set_params", "Changes the given settings in one step and keeps the others",
            {onePhoto(), patchArgument("params", "New values by name. A temperature or tint makes the white balance custom.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                applyPatch(workspace, arguments.photo("photo"), arguments.patch("params"), origin, std::move(done));
            }},
        {"reset_params", "Sets the given settings back to their defaults",
            {onePhoto(), settingsArgument("params", "Names of the settings")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                reset(workspace, arguments.photo("photo"), arguments.settings("params"), origin,
                    withChange(std::move(done)));
            }},
        {"set_tone_curve", "Replaces the whole tone curve", {onePhoto(), curveArgument("points", "New curve")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                applyPatch(workspace, arguments.photo("photo"),
                    {{{model::ParamId::tone_curve, arguments.curve("points")}}}, origin, std::move(done));
            }},
        {"set_profile", "Changes the colour profile",
            {onePhoto(), {"profile", "The id of a profile from list_profiles"}},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                applyPatch(workspace, arguments.photo("photo"),
                    {{{model::ParamId::profile, arguments.text("profile")}}}, origin, std::move(done));
            }},
        {"list_profiles", "The colour profiles this photo can use", {onePhoto()}, readHandler<describeProfiles>, true},
        {"set_white_balance_from_point", "Makes the colour at a point of the image neutral grey",
            {onePhoto(),
             {"revision", "The revision of the image the point was chosen on", ArgumentType::Integer, true, 0.0},
             {"x", "0 is the left edge of the upright image, 1 the right one", ArgumentType::Number, true, 0.0, 1.0},
             {"y", "0 is the top edge of the upright image, 1 the bottom one", ArgumentType::Number, true, 0.0, 1.0},
             {"radius", "Size of the measured area as a share of the sensor width, above 0", ArgumentType::Number, true,
              0.0, 1.0}},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                setWhiteBalanceFromPoint(workspace, arguments.photo("photo"),
                    static_cast<uint64_t>(arguments.integer("revision")), {arguments.number("x"), arguments.number("y")},
                    arguments.number("radius"), origin, withChange(std::move(done)));
            }},
        {"undo", "Takes back the last change of a photo", {onePhoto()}, stepHandler<undo>},
        {"redo", "Repeats the change that was taken back", {onePhoto()}, stepHandler<redo>},
        {"get_history", "All changes of a photo and the current position", {onePhoto()}, readHandler<describeHistory>,
            true},
        {"go_to_history", "Goes to an entry of the history without removing the others",
            {onePhoto(), {"position", "Position from get_history, 0 is the unedited photo", ArgumentType::Integer, true,
                          0.0}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                goTo(workspace, arguments.photo("photo"), static_cast<size_t>(arguments.integer("position")),
                    withChange(std::move(done)));
            }},
        {"copy_settings", "Copies settings from one photo to another. The profile is skipped between different cameras.",
            {photoArgument("from", "Full path of the photo to copy from"),
             photoArgument("to", "Full path of the photo to change"),
             settingsArgument("settings", "Names of the settings. Any of the three for white balance stands for all.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                copySettings(workspace, arguments.photo("from"), arguments.photo("to"), arguments.settings("settings"),
                    origin, withResult(std::move(done), copyToValue));
            }},
    };
}
}

const std::vector<CommandInfo> & commandList()
{
    static const std::vector<CommandInfo> list = describeAll();
    return list;
}

const CommandInfo * findCommand(std::string_view name)
{
    const auto it = std::ranges::find(commandList(), name, &CommandInfo::name);
    return it == commandList().end() ? nullptr : &*it;
}

void run(Workspace & workspace, std::string_view command, const Value::Object & arguments, Origin origin, CallDone done)
{
    const CommandInfo * info = findCommand(command);
    const auto checked = info ? checkArguments(info->arguments, arguments) :
        std::unexpected(model::Error{model::ErrorCode::NotFound,
            std::format("there is no command {}", safeText(command, MAX_TEXT))});
    if (checked)
        return info->handler(workspace, arguments, origin, std::move(done));
    workspace.submit({}, [error = checked.error()](Command & command) { command.finish(std::unexpected(error)); },
        withChange(std::move(done)));
}
}
