#include "job_commands.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include "command_support.h"
#include "core/photo_changes.h"
#include "edit_format.h"
#include "look_commands.h"
#include "text.h"
#include <model/append.h>

namespace core
{
namespace
{
GroupId toGroup(const std::string & text)
{
    uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    return error == std::errc() && end == text.data() + text.size() ? GroupId(value) : GroupId::None;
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
    case JobKind::LearnLook: return "learn_look";
    case JobKind::CheckLookPhotos: return "check_look_photos";
    }
    std::unreachable();
}

bool isAboutLooks(JobKind kind)
{
    return kind == JobKind::LearnLook || kind == JobKind::CheckLookPhotos;
}

Value describeItem(JobKind kind, const JobItem & item)
{
    Value::Object result{{"photo", toUtf8(item.photo.path)}};
    if (!item.result && item.progress > 0.0f)
        model::append(result, Value::Object{{"state", isAboutLooks(kind) ? "running" : "copying"},
            {"progress", item.progress}});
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
        model::append(result, Value::Object{{"state", "done"}, {"file", toUtf8((*item.result)->file)},
            {"was_there", (*item.result)->was_there},
            {"note", (*item.result)->note.empty() ? Value() : Value(safeText((*item.result)->note, MAX_MESSAGE))}});
    else if (*item.result && kind == JobKind::ReadCollection)
    {
        const CollectionResult & found = (*item.result)->collection;
        Value::List unread;
        for (const std::filesystem::path & folder : found.unread_folders)
            unread.push_back(toUtf8(folder));
        model::append(result, Value::Object{{"state", "done"}, {"files", found.files}, {"added", found.added},
            {"unreadable", found.unreadable}, {"unread_folders", std::move(unread)}});
    }
    else if (*item.result && kind == JobKind::Measure)
        model::append(result, Value::Object{{"state", "done"},
            {"sharpness", (*item.result)->sharpness ? Value(shortDouble(*(*item.result)->sharpness)) : Value()}});
    else if (*item.result && kind == JobKind::LearnLook)
        model::append(result, describeLearnedLook(*(*item.result)->learned));
    else if (*item.result && kind == JobKind::CheckLookPhotos)
        model::append(result, describeLookPhotos(*(*item.result)->checked));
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

ArgumentInfo jobArgument()
{
    return {"job", "Number of the job, from the command that started it", ArgumentType::Integer, true, 1.0};
}

ArgumentInfo groupArgument()
{
    return {"group", "The group from the job that made the change"};
}

template <model::Result<uint64_t> (*start)(Workspace &, GroupId)>
void groupHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    answerWithJob(workspace, [&workspace, group = toGroup(Arguments(arguments).text("group"))] {
        return start(workspace, group);
    }, std::move(done));
}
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

std::vector<CommandInfo> groupCommands()
{
    return {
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
    };
}

std::vector<CommandInfo> jobCommands()
{
    return {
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
