#include "edit_commands.h"

#include <string>
#include <utility>
#include "command_support.h"
#include "core/edit_rules.h"
#include "core/param_list.h"
#include "core/photo_changes.h"
#include "edit_format.h"
#include "job_commands.h"
#include "text.h"

namespace core
{
namespace
{
void applyValues(Workspace & workspace, model::PhotoId photo, model::EditPatch patch, Origin origin, CallDone done)
{
    const Action action = actionOf(patch);
    apply(workspace, std::move(photo), std::move(patch), action, origin, withChange(std::move(done)));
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
    case ParamType::Crop: return "crop";
    case ParamType::Switch: return "switch";
    case ParamType::Spots: return "spots";
    case ParamType::LocalAdjustments: return "gradients";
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
    if (!info.description.empty())
        result.push_back({"description", info.description});
    return result;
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
            {"action", entry.action ? Value(nameOf(*entry.action)) : Value()},
            {"label", safeText(entry.label, MAX_TEXT)},
            {"actor", toText(entry.actor)},
            {"group", groupToValue(entry.group)},
        });
    return Value::Object{{"position", document.history().position()}, {"entries", std::move(entries)}};
}

template <void (*step)(Workspace &, model::PhotoId, CommandDone)>
void stepHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    step(workspace, Arguments(arguments).photo("photo"), withChange(std::move(done)));
}

void startChangeJob(Workspace & workspace, const Value::Object & arguments, Origin origin, PhotoChange change,
    CallDone done)
{
    answerWithJob(workspace, [&workspace, photos = Arguments(arguments).photos("photos"), actor = origin.actor,
        change = std::move(change)] { return startChange(workspace, photos, actor, change); }, std::move(done));
}
}

std::vector<CommandInfo> editCommands()
{
    return {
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
                applyValues(workspace, arguments.photo("photo"), arguments.patch("params"), origin, std::move(done));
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
                applyValues(workspace, arguments.photo("photo"),
                    {{{model::ParamId::tone_curve, arguments.curve("points")}}}, origin, std::move(done));
            }},
        {"set_profile", "Changes the colour profile",
            {onePhoto(), {"profile", "The id of a profile from list_profiles"}},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                applyValues(workspace, arguments.photo("photo"),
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
        {"auto_white_balance", "Sets the white balance from an estimate of the light in the photo", {onePhoto()},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                autoWhiteBalance(workspace, Arguments(values).photo("photo"), origin, withChange(std::move(done)));
            }},
        {"set_crop", "Leaves only a part of the image. The settings angle and turn straighten and turn it. To make the crop "
            "larger, reset the setting crop first.",
            {onePhoto(),
             {"revision", "The revision of the image the part was chosen on", ArgumentType::Integer, true, 0.0},
             {"x", "Left edge, 0 to 1 of the upright image", ArgumentType::Number, true, 0.0, 1.0},
             {"y", "Top edge, 0 to 1 of the upright image", ArgumentType::Number, true, 0.0, 1.0},
             {"width", "Share of the width of the image", ArgumentType::Number, true, 0.0, 1.0},
             {"height", "Share of the height of the image", ArgumentType::Number, true, 0.0, 1.0}},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                setCrop(workspace, arguments.photo("photo"), static_cast<uint64_t>(arguments.integer("revision")),
                    {arguments.number("x"), arguments.number("y"), arguments.number("width"), arguments.number("height")},
                    origin, withChange(std::move(done)));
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
        {"copy_settings", "Copies settings from one photo to another. The profile and the spots are skipped between different "
            "cameras. Spots replace those of the other photo and get new sources there. Gradients replace those of the other photo and "
            "keep their place in the upright picture.",
            {photoArgument("from", "Full path of the photo to copy from"),
             photoArgument("to", "Full path of the photo to change"),
             settingsArgument("settings", "Names of the settings. Any of the three for white balance stands for all.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                copySettings(workspace, arguments.photo("from"), arguments.photo("to"), arguments.settings("settings"),
                    origin, withCopied(std::move(done)));
            }},
        {"copy_settings_many", "Starts to copy the settings one photo has now to many photos and returns the job. See job_status. "
            "The profile and the spots are skipped between different cameras. Spots replace those of each photo and get new sources "
            "there. Gradients replace those of each photo and keep their place in the upright picture. undo_group takes everything back.",
            {photoArgument("from", "Full path of the photo to copy from"), manyPhotos(),
             settingsArgument("settings", "Names of the settings. Any of the three for white balance stands for all.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                startCopy(workspace, arguments.photo("from"), arguments.photos("photos"), arguments.settings("settings"),
                    origin.actor, [&workspace, done = std::move(done)](const model::Result<uint64_t> & job) {
                        if (!done)
                            return;
                        if (job)
                            done(describeJob(*workspace.jobs().find(*job)));
                        else
                            done(std::unexpected(safeError(job.error())));
                    });
            }, false, false, true},
        {"set_params_many", "Starts to change the given settings of many photos, as set_params does for one, and returns the "
            "job. See job_status. undo_group takes everything back.",
            {manyPhotos(), patchArgument("params", "New values by name. A temperature or tint makes the white balance custom.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const model::EditPatch patch = Arguments(values).patch("params");
                startChangeJob(workspace, values, origin,
                    [patch](Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done) {
                        apply(workspace, std::move(photo), patch, actionOf(patch), origin, std::move(done));
                    }, std::move(done));
            }, false, false, true},
        {"reset_params_many", "Starts to set the given settings of many photos back to their defaults and returns the job. See "
            "job_status. undo_group takes everything back.",
            {manyPhotos(), settingsArgument("params", "Names of the settings")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                startChangeJob(workspace, values, origin, [settings = Arguments(values).settings("params")](
                    Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done) {
                        reset(workspace, std::move(photo), settings, origin, std::move(done));
                    }, std::move(done));
            }, false, false, true},
        {"auto_white_balance_many", "Starts to set the white balance of many photos, each from an estimate of its own light, and "
            "returns the job. See job_status. undo_group takes everything back.", {manyPhotos()},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                startChangeJob(workspace, values, origin, autoWhiteBalance, std::move(done));
            }, false, false, true},
    };
}
}
