#include "core/command_list.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <memory>
#include <utility>
#include "arguments.h"
#include "core/commands.h"
#include "core/edit_rules.h"
#include "core/export.h"
#include "core/param_list.h"
#include "core/photo_changes.h"
#include "edit_format.h"
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_TEXT = 200;
const size_t MAX_MESSAGE = 1000;

using Convert = std::function<Value(const CommandResult &)>;

model::Error safeError(const model::Error & error)
{
    return {error.code, safeText(error.message, MAX_MESSAGE)};
}

CommandDone withResult(CallDone done, Convert convert)
{
    return [done = std::move(done), convert = std::move(convert)](model::Result<CommandResult> result) {
        if (!done)
            return;
        if (result)
            done(convert(*result));
        else
            done(std::unexpected(safeError(result.error())));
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

Value namesOf(const std::vector<model::ParamId> & settings)
{
    Value::List names;
    for (const model::ParamId id : settings)
        names.push_back(findParam(id)->name);
    return names;
}

Value copyToValue(const CommandResult & result)
{
    Value::Object object = changeToObject(result);
    object.push_back({"skipped", namesOf(result.skipped)});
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
    case ParamType::Crop: return "crop";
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

Value groupToValue(GroupId group)
{
    return group == GroupId::None ? Value() : Value(toHex(static_cast<uint64_t>(group)));
}

GroupId toGroup(const std::string & text)
{
    uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    return error == std::errc() && end == text.data() + text.size() ? GroupId(value) : GroupId::None;
}

Value describePhoto(const Document & document)
{
    const model::Metadata & metadata = document.info().metadata;
    const model::Size size = document.imageSize();
    const auto numberOrNull = [](const auto & value) { return value ? Value(*value) : Value(); };
    return Value::Object{
        {"name", safeText(toUtf8(document.photo().path.filename()), MAX_TEXT)},
        {"width", size.width},
        {"height", size.height},
        {"make", safeText(metadata.make, MAX_TEXT)},
        {"model", safeText(metadata.model, MAX_TEXT)},
        {"lens", safeText(metadata.lens, MAX_TEXT)},
        {"picture_style", metadata.picture_style ? Value(safeText(*metadata.picture_style, MAX_TEXT)) : Value()},
        {"capture_time", metadata.capture_time ? Value(std::format("{:%Y-%m-%dT%H:%M:%S}", metadata.capture_time->local)) :
            Value()},
        {"iso", numberOrNull(metadata.iso)},
        {"shutter_seconds", numberOrNull(metadata.shutter_seconds)},
        {"aperture", numberOrNull(metadata.aperture)},
        {"focal_length", numberOrNull(metadata.focal_length)},
        {"rating", document.mark().rating},
        {"flag", toText(document.mark().flag)},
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
            {"group", groupToValue(entry.group)},
        });
    return Value::Object{{"position", document.history().position()}, {"entries", std::move(entries)}};
}

Value describePhotos(std::vector<ListedPhoto> listed)
{
    Value::List photos;
    for (const auto & [photo, has_edit, mark] : listed)
        photos.push_back(Value::Object{{"photo", toUtf8(photo.path)}, {"has_edit", has_edit}, {"rating", mark.rating},
            {"flag", toText(mark.flag)}});
    return Value::Object{{"photos", std::move(photos)}};
}

Value describePreview(Preview preview)
{
    Value histogram;
    if (preview.statistics)
    {
        const auto & [red, green, blue] = preview.statistics->histogram;
        const auto toList = [](const auto & bins) { return Value::List(bins.begin(), bins.end()); };
        histogram = Value::Object{{"red", toList(red)}, {"green", toList(green)}, {"blue", toList(blue)}};
    }
    return Value::Object{
        {"image", std::move(preview.jpeg)},
        {"mime_type", "image/jpeg"},
        {"width", preview.size.width},
        {"height", preview.size.height},
        {"revision", preview.revision},
        {"clipped_share", preview.statistics ? Value(preview.statistics->clipped_share) : Value()},
        {"histogram", std::move(histogram)},
    };
}

std::string_view nameOf(JobKind kind)
{
    switch (kind)
    {
    case JobKind::Export: return "export";
    case JobKind::Change: return "change";
    case JobKind::UndoGroup: return "undo_group";
    case JobKind::RedoGroup: return "redo_group";
    }
    std::unreachable();
}

Value describeItem(JobKind kind, const JobItem & item)
{
    Value::Object result{{"photo", toUtf8(item.photo.path)}};
    if (!item.result)
        result.push_back({"state", "waiting"});
    else if (*item.result && kind == JobKind::Change)
    {
        result.push_back({"state", "done"});
        result.push_back({"changed", (*item.result)->changed});
        result.push_back({"skipped", namesOf((*item.result)->skipped)});
    }
    else if (*item.result && kind != JobKind::Export)
        result.push_back({"state", (*item.result)->changed ? "done" : "skipped"});
    else if (*item.result)
    {
        result.push_back({"state", "done"});
        result.push_back({"file", toUtf8((*item.result)->file)});
    }
    else
    {
        const model::Error error = safeError(item.result->error());
        result.push_back({"state", error.code == model::ErrorCode::Cancelled ? "cancelled" : "failed"});
        result.push_back({"error", error.message});
    }
    return result;
}

Value describeJob(const Job & job)
{
    Value::List photos;
    for (const JobItem & item : job.items)
        photos.push_back(describeItem(job.kind, item));
    return Value::Object{
        {"job", job.number},
        {"kind", nameOf(job.kind)},
        {"group", groupToValue(job.group)},
        {"state", !job.isFinished() ? "running" : job.cancelled ? "cancelled" : "finished"},
        {"finished", job.finishedItems()},
        {"total", job.items.size()},
        {"photos", std::move(photos)},
    };
}

/// The action returns the number of the job to describe.
void answerWithJob(Workspace & workspace, std::function<model::Result<uint64_t>()> action, CallDone done)
{
    const auto value = std::make_shared<Value>();
    workspace.submit({}, [&workspace, action = std::move(action), value](Command & command) {
        const auto number = action();
        if (!number)
            return command.finish(std::unexpected(number.error()));
        const Job * job = workspace.jobs().find(*number);
        if (!job)
            return command.finish(std::unexpected(model::Error{model::ErrorCode::NotFound,
                std::format("there is no job {}", *number)}));
        *value = describeJob(*job);
        command.finish(CommandResult());
    }, withResult(std::move(done), [value](const CommandResult &) { return std::move(*value); }));
}

template <typename T>
std::function<void(model::Result<T>)> withValue(CallDone done, Value (*describe)(T))
{
    return [done = std::move(done), describe](model::Result<T> result) {
        if (!done)
            return;
        if (result)
            done(describe(std::move(*result)));
        else
            done(std::unexpected(safeError(result.error())));
    };
}

ArgumentInfo longestSide(std::string description, bool required)
{
    return {"longest_side", std::move(description), ArgumentType::Integer, required, 16.0, 65535.0};
}

ArgumentInfo regionArgument()
{
    ArgumentInfo region{"region", "Part of the upright image, 0 to 1 of its width and height. Without it the whole image.",
        ArgumentType::Object, false};
    for (const char * name : {"x", "y", "width", "height"})
        region.content.push_back({name, "", ArgumentType::Number, true, 0.0, 1.0});
    return region;
}

ArgumentInfo jobArgument()
{
    return {"job", "Number of the job, from the command that started it", ArgumentType::Integer, true, 1.0};
}

ArgumentInfo manyPhotos()
{
    return photosArgument("photos", "Full paths of the photos");
}

ArgumentInfo groupArgument()
{
    return {"group", "The group from the job that made the change"};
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

void startChangeJob(Workspace & workspace, const Value::Object & arguments, Origin origin, PhotoChange change,
    CallDone done)
{
    answerWithJob(workspace, [&workspace, photos = Arguments(arguments).photos("photos"), actor = origin.actor,
        change = std::move(change)] { return startChange(workspace, photos, actor, change); }, std::move(done));
}

template <model::Result<uint64_t> (*start)(Workspace &, GroupId)>
void groupHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    answerWithJob(workspace, [&workspace, group = toGroup(Arguments(arguments).text("group"))] {
        return start(workspace, group);
    }, std::move(done));
}

std::vector<CommandInfo> describeAll()
{
    return {
        {"list_photos", "The raw photos directly in a folder, sorted by name, with their rating and flag, and whether each has a saved edit",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                listPhotos(workspace, Arguments(values).folder("folder"), withValue(std::move(done), describePhotos));
            }, true},
        {"get_photo_info", "Size of the finished image with its crop, camera, lens, picture style, capture time, exposure, rating and flag of a photo", {onePhoto()}, readHandler<describePhoto>, true},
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
        {"copy_settings", "Copies settings from one photo to another. The profile is skipped between different cameras.",
            {photoArgument("from", "Full path of the photo to copy from"),
             photoArgument("to", "Full path of the photo to change"),
             settingsArgument("settings", "Names of the settings. Any of the three for white balance stands for all.")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                copySettings(workspace, arguments.photo("from"), arguments.photo("to"), arguments.settings("settings"),
                    origin, withResult(std::move(done), copyToValue));
            }},
        {"copy_settings_many", "Starts to copy the settings one photo has now to many photos and returns the job. See job_status. "
            "The profile is skipped between different cameras. undo_group takes everything back.",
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
                        apply(workspace, std::move(photo), patch, labelOf(patch), origin, std::move(done));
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
        {"rate_photos", "Starts to set the rating, the flag or both and returns the job. See job_status. This is no edit: the "
            "picture and its history stay the same. undo_group takes everything back.",
            {manyPhotos(),
             {"rating", "Stars, 0 removes the rating", ArgumentType::Integer, false, 0.0, double(Mark::MAX_RATING)},
             {"flag", "What the user decided about the photos", ArgumentType::Text, false, {}, {},
              {toText(Flag::None), toText(Flag::Picked), toText(Flag::Rejected)}}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                MarkPatch patch;
                if (arguments.has("rating"))
                    patch.rating = static_cast<int>(arguments.integer("rating"));
                if (arguments.has("flag"))
                    for (const Flag flag : {Flag::None, Flag::Picked, Flag::Rejected})
                        if (arguments.text("flag") == toText(flag))
                            patch.flag = flag;
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), patch] {
                    return startMarking(workspace, photos, patch);
                }, std::move(done));
            }, false, false, true},
        {"undo_group", "Starts to take back a change to many photos and returns the job. A photo that was changed since then is "
            "skipped. It works until the program that made the change ends.", {groupArgument()}, groupHandler<startUndo>, false,
            false, true},
        {"redo_group", "Starts to repeat what undo_group took back and returns the job", {groupArgument()},
            groupHandler<startRedo>, false, false, true},
        {"render_preview", "The photo with its current edit as a JPEG, with a histogram, the share of clipped pixels from 0 "
            "to 1, and the revision that commands with a position need",
            {onePhoto(), longestSide("Width or height in pixels, whichever is larger. A photo is never enlarged.", true),
             regionArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                PreviewOptions options{static_cast<int32_t>(arguments.integer("longest_side"))};
                if (arguments.has("region"))
                {
                    const Arguments region = arguments.object("region");
                    options.region = {region.number("x"), region.number("y"), region.number("width"),
                        region.number("height")};
                }
                renderPreview(workspace, arguments.photo("photo"), options, withValue(std::move(done), describePreview));
            }, true},
        {"export_start", "Starts to write photos with their edits as JPEG files and returns the job. See job_status. A file "
            "with the same name is kept, and the new one gets a number.",
            {manyPhotos(),
             {"folder", "Full path of an existing folder for the files", ArgumentType::Folder},
             longestSide("Largest width or height in pixels. Without it the size of the photo.", false),
             {"quality", "JPEG quality, 99 without it", ArgumentType::Integer, false, 1.0, 100.0},
             {"replace", "Replace files that PixelLight exported before and nobody has changed since. Without it false.",
              ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                ExportOptions options{arguments.folder("folder")};
                if (arguments.has("longest_side"))
                    options.longest_side = static_cast<int32_t>(arguments.integer("longest_side"));
                if (arguments.has("quality"))
                    options.jpeg.quality = static_cast<int>(arguments.integer("quality"));
                options.replace = arguments.has("replace") && arguments.boolean("replace");
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), options] {
                    return startExport(workspace, photos, options);
                }, std::move(done));
            }, false, true, true},
        {"job_status", "Progress of a job, with the result or error of each photo", {jobArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [job = static_cast<uint64_t>(Arguments(values).integer("job"))] { return job; },
                    std::move(done));
            }, true},
        {"job_cancel", "Cancels a job. A file that is being written is finished. Files that were written and photos that were changed "
            "stay as they are.",
            {jobArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, job = static_cast<uint64_t>(Arguments(values).integer("job"))] {
                    return workspace.jobs().cancel(job).transform([job] { return job; });
                }, std::move(done));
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

model::Result<void> checkCall(std::string_view command, const Value::Object & arguments)
{
    const CommandInfo * info = findCommand(command);
    return info ? checkArguments(info->arguments, arguments) :
        std::unexpected(model::Error{model::ErrorCode::NotFound,
            std::format("there is no command {}", safeText(command, MAX_TEXT))});
}

void run(Workspace & workspace, std::string_view command, const Value::Object & arguments, Origin origin, CallDone done)
{
    const auto checked = checkCall(command, arguments);
    if (checked)
        return findCommand(command)->handler(workspace, arguments, origin, std::move(done));
    workspace.submit({}, [error = checked.error()](Command & command) { command.finish(std::unexpected(error)); },
        withChange(std::move(done)));
}
}
