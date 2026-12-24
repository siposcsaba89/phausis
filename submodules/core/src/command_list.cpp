#include "core/command_list.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <iterator>
#include <memory>
#include <utility>
#include "arguments.h"
#include "core/commands.h"
#include "core/edit_rules.h"
#include "core/export.h"
#include "core/file_changes.h"
#include "core/folder_changes.h"
#include "core/param_list.h"
#include "core/photo_changes.h"
#include "core/photo_names.h"
#include "core/spots.h"
#include "edit_format.h"
#include "import_commands.h"
#include "preset_commands.h"
#include "search_commands.h"
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_TEXT = 200;
const size_t MAX_MESSAGE = 1000;
}

model::Error safeError(const model::Error & error)
{
    return {error.code, safeText(error.message, MAX_MESSAGE)};
}

namespace
{

using Convert = std::function<Value(const CommandResult &)>;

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

}

CommandDone withCopied(CallDone done)
{
    return withResult(std::move(done), [](const CommandResult & result) {
        Value::Object object = changeToObject(result);
        object.push_back({"skipped", namesOf(result.skipped)});
        return object;
    });
}

namespace
{

void read(Workspace & workspace, model::PhotoId photo, Value (*describe)(const Document &), CallDone done)
{
    const auto value = std::make_shared<Value>();
    workspace.submit({std::move(photo)}, [describe, value](Command & command) {
        *value = describe(command.document());
        command.finish(CommandResult{false, command.document().revision()});
    }, withResult(std::move(done), [value](const CommandResult &) { return std::move(*value); }));
}

void applyPatch(Workspace & workspace, model::PhotoId photo, model::EditPatch patch, Origin origin, CallDone done)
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

std::string_view nameOf(model::LensDataSource source)
{
    switch (source)
    {
    case model::LensDataSource::File: return "file";
    case model::LensDataSource::LensList: return "lens_list";
    case model::LensDataSource::Measured: return "measured";
    }
    std::unreachable();
}

/// The renderer measures the fringes, unless the file tells them. render_preview says what was used in the end.
Value describeLens(const model::LensInfo & lens)
{
    return Value::Object{
        {"fringe_correction", nameOf(lens.fringes && lens.fringes_source == model::LensDataSource::File ?
            model::LensDataSource::File : model::LensDataSource::Measured)},
        {"distortion_correction", lens.distortion ? Value(nameOf(lens.distortion_source)) : Value()},
        {"vignetting_correction", lens.vignetting ? Value(nameOf(lens.vignetting_source)) : Value()}};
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
        {"lens_corrections", describeLens(document.info().lens)},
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
            {"action", entry.action ? Value(nameOf(*entry.action)) : Value()},
            {"label", safeText(entry.label, MAX_TEXT)},
            {"actor", toText(entry.actor)},
            {"group", groupToValue(entry.group)},
        });
    return Value::Object{{"position", document.history().position()}, {"entries", std::move(entries)}};
}

Value describeSpots(const Document & document)
{
    const color::Geometry geometry = document.geometry();
    Value::List spots;
    for (const model::Spot & spot : document.state()->spots)
    {
        const Eigen::Vector2f centre = geometry.sensorToImage({spot.centre.x, spot.centre.y});
        const Eigen::Vector2f source = geometry.sensorToImage({spot.source.x, spot.source.y});
        spots.push_back(Value::Object{{"index", spots.size()}, {"x", centre.x()}, {"y", centre.y()}, {"radius", spot.radius},
            {"source_x", source.x()}, {"source_y", source.y()}, {"own_source", spot.own_source}});
    }
    return Value::Object{{"revision", document.revision()}, {"spots", std::move(spots)}};
}

ArgumentInfo revisionArgument(std::string description)
{
    return {"revision", std::move(description), ArgumentType::Integer, true, 0.0};
}

ArgumentInfo spotIndex()
{
    return {"index", "The number of the spot from list_spots", ArgumentType::Integer, true, 0.0, double(model::Spot::MAX_COUNT)};
}

ArgumentInfo place(const char * name, const char * description, bool required)
{
    return {name, description, ArgumentType::Number, required, 0.0, 1.0};
}

ArgumentInfo spotRadius(bool required)
{
    return {"radius", "Share of the width of the whole photo without a crop, before it is turned upright", ArgumentType::Number,
        required, double(model::Spot::MIN_RADIUS), double(model::Spot::MAX_RADIUS)};
}

/// Both numbers or none.
model::Result<std::optional<model::Point>> optionalPlace(const Arguments & arguments, const char * x, const char * y)
{
    if (arguments.has(x) != arguments.has(y))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::format("{} and {} are only possible together", x, y)});
    return arguments.has(x) ? std::optional(model::Point{arguments.number(x), arguments.number(y)}) : std::nullopt;
}

void addSpotHandler(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    const auto source = optionalPlace(arguments, "source_x", "source_y");
    if (!source)
        return done ? done(std::unexpected(source.error())) : void();
    addSpot(workspace, arguments.photo("photo"), static_cast<uint64_t>(arguments.integer("revision")),
        {arguments.number("x"), arguments.number("y")}, arguments.number("radius"), *source, origin, withChange(std::move(done)));
}

void changeSpotHandler(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    const auto centre = optionalPlace(arguments, "x", "y"), source = optionalPlace(arguments, "source_x", "source_y");
    if (!centre || !source)
        return done ? done(std::unexpected((centre ? source : centre).error())) : void();
    SpotChange change{.centre = *centre, .source = *source};
    if (arguments.has("radius"))
        change.radius = arguments.number("radius");
    change.finds_source = arguments.has("find_source") && arguments.boolean("find_source");
    changeSpot(workspace, arguments.photo("photo"), static_cast<uint64_t>(arguments.integer("revision")),
        static_cast<size_t>(arguments.integer("index")), change, origin, withChange(std::move(done)));
}

Value describeFolders(std::vector<std::filesystem::path> listed)
{
    Value::List folders;
    for (const std::filesystem::path & folder : listed)
        folders.push_back(toUtf8(folder));
    return Value::Object{{"folders", std::move(folders)}};
}

Value describePhotos(std::vector<ListedPhoto> listed)
{
    Value::List photos;
    for (const ListedPhoto & photo : listed)
        photos.push_back(Value::Object{{"photo", toUtf8(photo.photo.path)}, {"has_edit", photo.has_edit},
            {"rating", photo.mark.rating}, {"flag", toText(photo.mark.flag)}});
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
        {"detail_skipped", preview.detail_skipped},
        {"fringe_correction", preview.fringes_corrected ? Value(nameOf(*preview.fringes_corrected)) : Value()},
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
    case JobKind::Move: return "move";
    case JobKind::Rename: return "rename";
    case JobKind::Recycle: return "recycle";
    case JobKind::MoveJpegs: return "move_jpegs";
    case JobKind::Import: return "import";
    case JobKind::ReadCollection: return "read_collection";
    case JobKind::Measure: return "measure_sharpness";
    }
    std::unreachable();
}

Value::Object describeMoved(const MovedFiles & moved)
{
    Value::List others, left;
    for (const std::filesystem::path & file : moved.others)
        others.push_back(toUtf8(file));
    for (const LeftFile & file : moved.left)
        left.push_back(Value::Object{{"file", toUtf8(file.file)}, {"reason", safeText(file.reason, MAX_MESSAGE)},
            {"failed", file.failed}});
    return {{"state", moved.is_copy ? "copied" : moved.has_other_name ? "other_name" : moved.isComplete() ? "done" : "incomplete"},
        {"file", moved.photo.empty() ? Value() : Value(toUtf8(moved.photo))}, {"others", std::move(others)},
        {"left", std::move(left)}};
}

Value describeRenamed(MovedFiles moved)
{
    return describeMoved(moved);
}

Value describeNames(const std::vector<PlannedName> & plan)
{
    Value::List photos;
    for (const PlannedName & name : plan)
    {
        const bool has_problem = name.problem != NameProblem::None;
        photos.push_back(Value::Object{{"photo", toUtf8(name.photo.path)},
            {"state", has_problem ? "problem" : name.isChange() ? "new_name" : "unchanged"},
            {"name", toUtf8(name.new_photo.path.filename())}, {"has_suffix", name.has_suffix}});
        if (has_problem)
            std::get<Value::Object>(photos.back().data).push_back({"reason", describe(name.problem)});
    }
    return Value::Object{
        {"new_names", std::ranges::count_if(plan, &PlannedName::isChange)},
        {"problems", plan.size() - std::ranges::count(plan, NameProblem::None, &PlannedName::problem)},
        {"photos", std::move(photos)},
    };
}

Value describeFolder(std::filesystem::path folder)
{
    return Value::Object{{"folder", toUtf8(folder)}};
}

Value describePairs(PairedJpegs found)
{
    Value::List sure, doubtful, unread;
    uint64_t sure_size = 0, doubtful_size = 0;
    for (const PairedJpeg & pair : found.pairs)
    {
        Value::Object item{{"jpeg", toUtf8(pair.jpeg)}, {"photo", toUtf8(pair.photo)}, {"size", pair.size}};
        (pair.doubt ? doubtful_size : sure_size) += pair.size;
        if (pair.doubt)
            item.push_back({"reason", describe(*pair.doubt)});
        (pair.doubt ? doubtful : sure).push_back(std::move(item));
    }
    for (const std::filesystem::path & folder : found.unread_folders)
        unread.push_back(toUtf8(folder));
    return Value::Object{
        {"sure_count", sure.size()},
        {"sure_size", sure_size},
        {"doubtful_count", doubtful.size()},
        {"doubtful_size", doubtful_size},
        {"sure", std::move(sure)},
        {"doubtful", std::move(doubtful)},
        {"unread_folders", std::move(unread)},
    };
}

Value describeItem(JobKind kind, const JobItem & item)
{
    Value::Object result{{"photo", toUtf8(item.photo.path)}};
    if (!item.result && item.progress > 0.0f)
        result.append_range(Value::Object{{"state", "copying"}, {"progress", item.progress}});
    else if (!item.result)
        result.push_back({"state", "waiting"});
    else if (*item.result && (!(*item.result)->moved.photo.empty() || kind == JobKind::Move || kind == JobKind::Recycle || kind == JobKind::MoveJpegs))
        std::ranges::move(describeMoved((*item.result)->moved), std::back_inserter(result));
    else if (*item.result && kind == JobKind::Change)
    {
        result.push_back({"state", "done"});
        result.push_back({"changed", (*item.result)->changed});
        result.push_back({"skipped", namesOf((*item.result)->skipped)});
    }
    else if (*item.result && kind == JobKind::Import)
        result.append_range(Value::Object{{"state", "done"}, {"file", toUtf8((*item.result)->file)},
            {"was_there", (*item.result)->was_there},
            {"note", (*item.result)->note.empty() ? Value() : Value(safeText((*item.result)->note, MAX_MESSAGE))}});
    else if (*item.result && kind == JobKind::ReadCollection)
    {
        const CollectionResult & found = (*item.result)->collection;
        Value::List unread;
        for (const std::filesystem::path & folder : found.unread_folders)
            unread.push_back(toUtf8(folder));
        result.append_range(Value::Object{{"state", "done"}, {"files", found.files}, {"added", found.added},
            {"unreadable", found.unreadable}, {"unread_folders", std::move(unread)}});
    }
    else if (*item.result && kind == JobKind::Measure)
        result.append_range(Value::Object{{"state", "done"},
            {"sharpness", (*item.result)->sharpness ? Value(shortDouble(*(*item.result)->sharpness)) : Value()}});
    else if (*item.result && kind != JobKind::Export)
        result.push_back({"state", (*item.result)->changed ? "done" : "skipped"});
    else if (*item.result)
    {
        result.push_back({"state", "done"});
        result.push_back({"file", toUtf8((*item.result)->file)});
        result.push_back({"detail_skipped", (*item.result)->detail_skipped});
    }
    else
    {
        const model::Error error = safeError(item.result->error());
        result.push_back({"state", error.code == model::ErrorCode::Cancelled ? "cancelled" : "failed"});
        result.push_back({"error", error.message});
    }
    return result;
}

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

namespace
{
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

std::vector<ArgumentInfo> renameArguments()
{
    return {manyPhotos(),
        {"date", "Start with the day the photo was taken, as 2020-08-01. Without it true.", ArgumentType::Boolean, false},
        {"place", "A place or another text for all photos", ArgumentType::Text, false},
        {"number", "The last part: the last digits of the present name, a new counter in the order of the photos, or nothing. "
            "Without it original.", ArgumentType::Text, false, {}, {}, {"original", "counter", "none"}},
        {"first_number", "Of the counter, 1 without it", ArgumentType::Integer, false, 0.0, 999999999.0}};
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

void planRenaming(Workspace & workspace, const Value::Object & values, CallDone done,
    std::function<model::Result<Value>(const std::vector<PlannedName> &)> use)
{
    const Arguments arguments(values);
    NamePattern pattern;
    if (arguments.has("date"))
        pattern.has_date = arguments.boolean("date");
    if (arguments.has("place"))
        pattern.place = arguments.text("place");
    if (arguments.has("number"))
        pattern.number = arguments.text("number") == "counter" ? NumberPart::Counter :
            arguments.text("number") == "none" ? NumberPart::None : NumberPart::Original;
    if (arguments.has("first_number"))
        pattern.first_number = arguments.integer("first_number");
    std::vector<PhotoToName> photos;
    for (model::PhotoId & photo : arguments.photos("photos"))
        photos.push_back({std::move(photo)});
    readNameFacts(workspace, std::move(photos), pattern.has_date, nullptr, nullptr,
        [pattern, use = std::move(use), done = std::move(done)](const model::Result<NameFacts> & facts) {
            if (done)
                done(facts.and_then([&](const NameFacts & known) { return planNames(known, pattern); }).and_then(use)
                    .transform_error(safeError));
        });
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
        {"list_spots", "The places of a photo that are repaired, such as dust on the sensor. Positions are 0 to 1 of the upright "
            "image, and outside of it when the crop hides them. The revision is for change_spot and remove_spot.", {onePhoto()},
            readHandler<describeSpots>, true},
        {"add_spot", "Repairs a round place, such as dust on the sensor or a small blemish, with another area of the photo. It "
            "becomes the last one of list_spots.",
            {onePhoto(), revisionArgument("The revision of the image the place was chosen on"),
             place("x", "Centre, 0 is the left edge of the upright image, 1 the right one", true),
             place("y", "Centre, 0 is the top edge of the upright image, 1 the bottom one", true), spotRadius(true),
             place("source_x", "Centre of the area it is repaired with, in the upright image. Without it the program finds the best "
                "one nearby.", false),
             place("source_y", "Together with source_x", false)}, addSpotHandler},
        {"change_spot", "Moves a spot, changes its size or the area it is repaired with. When a spot has a source that the program "
            "found, it finds a new one.",
            {onePhoto(), revisionArgument("The revision from list_spots"), spotIndex(), place("x", "New centre in the upright image", false),
             place("y", "Together with x", false), spotRadius(false),
             place("source_x", "New centre of the source in the upright image", false),
             place("source_y", "Together with source_x", false),
             {"find_source", "true lets the program find the source again when it was given", ArgumentType::Boolean, false}},
            changeSpotHandler},
        {"remove_spot", "Shows one spot as it was. reset_params with the setting spots removes all.",
            {onePhoto(), revisionArgument("The revision from list_spots"), spotIndex()},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                removeSpot(workspace, arguments.photo("photo"), static_cast<uint64_t>(arguments.integer("revision")),
                    static_cast<size_t>(arguments.integer("index")), origin, withChange(std::move(done)));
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
            "cameras. Spots replace those of the other photo and get new sources there.",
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
            "there. undo_group takes everything back.",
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
            "to 1, and the revision that commands with a position need. detail_skipped: the graphics memory is too small "
            "for the noise reduction and the sharpening. fringe_correction: where its data comes from, null when it is off or "
            "could not be measured in this photo",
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
        {"export_start", "Starts to write photos with their edits as JPEG or TIFF files and returns the job. See job_status. A file "
            "with the same name is kept, and the new one gets a number. detail_skipped in the result: the graphics memory was too small for the "
            "noise reduction and the sharpening.",
            {manyPhotos(),
             {"folder", "Full path of an existing folder for the files", ArgumentType::Folder},
             longestSide("Largest width or height in pixels. Without it the size of the photo.", false),
             {.name = "format", .description = "jpeg, or tiff with 16 bits per colour and without loss, for editing in other "
              "programs. Without it jpeg.", .required = false, .allowed = {"jpeg", "tiff"}},
             {"quality", "JPEG quality, 99 without it", ArgumentType::Integer, false, 1.0, 100.0},
             {"replace", "Replace files that PixelLight exported before and nobody has changed since. Without it false.",
              ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                ExportOptions options{arguments.folder("folder")};
                if (arguments.has("longest_side"))
                    options.longest_side = static_cast<int32_t>(arguments.integer("longest_side"));
                if (arguments.has("format") && arguments.text("format") == "tiff")
                    options.image = model::TiffOptions{};
                else if (arguments.has("quality"))
                    options.image = model::JpegOptions{.quality = static_cast<int>(arguments.integer("quality"))};
                options.replace = arguments.has("replace") && arguments.boolean("replace");
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), options] {
                    return startExport(workspace, photos, options);
                }, std::move(done));
            }, false, true, true},
        {"move_photos", "Starts to move photos to another folder and returns the job. See job_status. The saved edit, .xmp files and "
            "the JPEG of the camera, also one in the subfolder JPEG, go with a photo. Nothing is replaced: a photo stays when one "
            "of its files exists there already. To another drive, also from a memory card, the files are copied, read back and "
            "compared, and then the originals are deleted for good, not to the recycle bin. When the originals cannot be deleted, "
            "the state of the photo is \"copied\" and they are in \"left\". It cannot be undone.",
            {manyPhotos(), {"folder", "Full path of an existing folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), folder = arguments.folder("folder")] {
                    return startMoving(workspace, photos, folder);
                }, std::move(done));
            }, false, true, true},
        {"rename_photo", "Gives a photo another name in its folder, together with its saved edit, .xmp files and the JPEG of the "
            "camera, also one in the subfolder JPEG. Nothing is replaced. It cannot be undone, but the photo can be renamed again.",
            {onePhoto(), {"name", "New name without the extension"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                renamePhoto(workspace, arguments.photo("photo"), arguments.text("name"),
                    withValue(std::move(done), describeRenamed));
            }, false, true},
        {"preview_rename_photos", "The names rename_photos would give, without changing anything. The state of a photo is new_name, "
            "unchanged, or problem with a reason. A name that is taken gets a number, such as \" (2)\".", renameArguments(),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                planRenaming(workspace, values, std::move(done), describeNames);
            }, true},
        {"rename_photos", "Starts to rename many photos by one pattern, such as 2020-08-01_Place_7784, and returns the job. See "
            "job_status, and preview_rename_photos for the names. The files of a photo go with it, as with rename_photo. Nothing is "
            "replaced: a name that is taken gets a number, such as \" (2)\". A photo without a capture time or number that the "
            "pattern needs keeps its name. undo_group takes everything back.", renameArguments(),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                planRenaming(workspace, values, std::move(done), [&workspace](const std::vector<PlannedName> & plan) {
                    return startRenaming(workspace, plan).transform([&](uint64_t job) {
                        return describeJob(*workspace.jobs().find(job));
                    });
                });
            }, false, false, true},
        {"recycle_photos", "Starts to move photos to the recycle bin and returns the job. See job_status. The saved edit, .xmp "
            "files and the JPEG of the camera, also one in the subfolder JPEG, go with a photo. A photo that the recycle bin would not keep stays.",
            {manyPhotos()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, photos = Arguments(values).photos("photos")] {
                    return startRecycling(workspace, photos);
                }, std::move(done));
            }, false, true, true, true},
        {"list_paired_jpegs", "JPEG files with the same name as a raw photo beside them, with their size in bytes. The sure ones "
            "were written by the camera together with the photo, the doubtful ones have a reason.",
            {{"folder", "Full path of the folder", ArgumentType::Folder},
             {"subfolders", "Also look into the folders inside. Without it false.", ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                listPairedJpegs(workspace, arguments.folder("folder"),
                    arguments.has("subfolders") && arguments.boolean("subfolders"), withValue(std::move(done), describePairs));
            }, true},
        {"move_paired_jpegs", "Starts to move JPEG files of the camera to a folder beside them and returns the job. See "
            "job_status. Each one is checked again, and doubtful ones stay.",
            {photosArgument("jpegs", "Full paths of the sure files from list_paired_jpegs"),
             {"subfolder", "Name of the folder, JPEG without it. It is made when it is missing.", ArgumentType::Text, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                std::vector<std::filesystem::path> jpegs;
                for (model::PhotoId & jpeg : arguments.photos("jpegs"))
                    jpegs.push_back(std::move(jpeg.path));
                answerWithJob(workspace, [&workspace, jpegs, name = arguments.has("subfolder") ? arguments.text("subfolder") : "JPEG"] {
                    return startMovingJpegs(workspace, jpegs, name);
                }, std::move(done));
            }, false, true, true},
        {"list_folders", "The folders directly in a folder, sorted by name. Links to other places are left out.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                listFolders(workspace, Arguments(values).folder("folder"),
                    withValue<std::vector<std::filesystem::path>>(std::move(done), describeFolders));
            }, true},
        {"create_folder", "Makes a new folder in an existing one and returns its path. It fails when the name exists already.",
            {{"folder", "Full path of the existing folder", ArgumentType::Folder}, {"name", "Name of the new folder"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                createFolder(workspace, arguments.folder("folder"), arguments.text("name"),
                    withValue<std::filesystem::path>(std::move(done), describeFolder));
            }},
        {"delete_empty_folder", "Removes a folder only when nothing is in it. A folder with content stays, also when the content "
            "is a hidden file such as desktop.ini or Thumbs.db.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const std::filesystem::path folder = Arguments(values).folder("folder");
                deleteEmptyFolder(workspace, folder, [folder, done = withValue<std::filesystem::path>(std::move(done),
                    describeFolder)](const model::Result<void> & result) { done(result.transform([&] { return folder; })); });
            }, false, true},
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
    static const std::vector<CommandInfo> list = [] {
        std::vector<CommandInfo> all = describeAll();
        all.append_range(presetCommands());
        all.append_range(searchCommands());
        all.append_range(importCommands());
        return all;
    }();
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
