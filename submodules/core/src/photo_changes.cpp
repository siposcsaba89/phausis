#include "core/photo_changes.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include "core/commands.h"
#include "rename_steps.h"

namespace core
{
namespace
{
const size_t PHOTOS_AT_ONCE = 16;

using ChangeOne = std::function<void(const model::PhotoId &, CommandDone)>;

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

uint64_t startJob(Workspace & workspace, JobKind kind, GroupId group, const std::vector<model::PhotoId> & photos,
    ChangeOne change)
{
    std::set<model::PhotoId> known;
    std::vector<model::PhotoId> different;
    for (const model::PhotoId & photo : photos)
        if (known.insert(photo).second)
            different.push_back(photo);
    return workspace.jobs().start(kind, std::move(different), [change = std::move(change)](JobStep step) {
        if (!step.startWriting())
            return;
        change(step.photo(), [step](model::Result<CommandResult> result) mutable {
            step.finish(std::move(result).transform([](CommandResult && changed) {
                return JobResult{{}, changed.changed, std::move(changed.skipped)};
            }));
        });
    }, {PHOTOS_AT_ONCE, group});
}

void setMark(Command & command, const Mark & mark)
{
    Document & document = command.document();
    const auto result = document.setMark(mark);
    if (result)
        command.finish(CommandResult{*result == CommitResult::Added, document.revision()});
    else
        command.finish(std::unexpected(result.error()));
}

model::Result<uint64_t> startStep(Workspace & workspace, GroupId group, JobKind kind)
{
    const std::vector<ChangedPhoto> * changed = workspace.services().gallery->find(group);
    if (!changed)
        return error(model::ErrorCode::NotFound,
            "this group is not known. Only the program that made a change can take it back, and only until it ends.");
    if (workspace.jobs().isRunning(group))
        return error(model::ErrorCode::InvalidValue, "a job still works on this group, wait for its end or cancel it");
    const bool back = kind == JobKind::UndoGroup;
    if (std::ranges::any_of(*changed, [](const ChangedPhoto & photo) { return photo.name.has_value(); }))
        return startRenamingStep(workspace, group, back);
    std::vector<model::PhotoId> photos;
    std::map<model::PhotoId, MarkChange> marks;
    for (const auto & [photo, mark, name] : *changed)
    {
        photos.push_back(photo);
        if (mark)
            marks.emplace(photo, *mark);
    }
    return startJob(workspace, kind, group, photos,
        [&workspace, group, back, marks = std::move(marks)](const model::PhotoId & photo, CommandDone done) {
            const auto mark = marks.find(photo);
            if (mark == marks.end())
                return (back ? undoGroup : redoGroup)(workspace, photo, group, std::move(done));
            const auto [before, after] = mark->second;
            workspace.submit({photo}, [from = back ? after : before, to = back ? before : after](Command & command) {
                setMark(command, command.document().mark() == from ? to : command.document().mark());
            }, std::move(done));
        });
}
}

uint64_t startChange(Workspace & workspace, std::vector<model::PhotoId> photos, Actor actor, PhotoChange change)
{
    const GroupId group = randomGroupId();
    const auto gallery = workspace.services().gallery;
    gallery->begin(group);
    return startJob(workspace, JobKind::Change, group, photos,
        [&workspace, gallery, origin = Origin(actor, group), change = std::move(change)](const model::PhotoId & photo,
            CommandDone done) {
            change(workspace, photo, origin, [=](model::Result<CommandResult> result) {
                if (result && result->changed)
                    gallery->add(origin.group, {photo});
                done(std::move(result));
            });
        });
}

void startCopy(Workspace & workspace, model::PhotoId from, std::vector<model::PhotoId> photos,
    std::set<model::ParamId> settings, Actor actor, std::function<void(model::Result<uint64_t>)> done)
{
    const auto number = std::make_shared<uint64_t>();
    workspace.submit({std::move(from)}, [=, &workspace](Command & command) {
        const auto copied = takeSettings(command.document(), settings);
        if (!copied)
            return command.finish(std::unexpected(copied.error()));
        *number = startChange(workspace, photos, actor,
            [copied = *copied](Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done) {
                pasteSettings(workspace, std::move(photo), copied, origin, std::move(done));
            });
        command.finish(CommandResult{false, command.document().revision()});
    }, [number, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return *number; }));
    });
}

model::Result<uint64_t> startMarking(Workspace & workspace, std::vector<model::PhotoId> photos, MarkPatch patch)
{
    if (!patch.rating && !patch.flag)
        return error(model::ErrorCode::InvalidValue, "a rating or a flag is needed");
    if (patch.rating && (*patch.rating < 0 || *patch.rating > Mark::MAX_RATING))
        return error(model::ErrorCode::InvalidValue, std::format("the rating must be from 0 to {}", Mark::MAX_RATING));
    const GroupId group = randomGroupId();
    const auto gallery = workspace.services().gallery;
    gallery->begin(group);
    return startJob(workspace, JobKind::Change, group, photos,
        [&workspace, gallery, group, patch](const model::PhotoId & photo, CommandDone done) {
            const auto change = std::make_shared<MarkChange>();
            workspace.submit({photo}, [change, patch](Command & command) {
                const Mark before = command.document().mark();
                *change = {before, {patch.rating.value_or(before.rating), patch.flag.value_or(before.flag)}};
                setMark(command, change->after);
            }, [=](model::Result<CommandResult> result) {
                if (result && result->changed)
                    gallery->add(group, {photo, *change});
                done(std::move(result));
            });
        });
}

model::Result<uint64_t> startUndo(Workspace & workspace, GroupId group)
{
    return startStep(workspace, group, JobKind::UndoGroup);
}

model::Result<uint64_t> startRedo(Workspace & workspace, GroupId group)
{
    return startStep(workspace, group, JobKind::RedoGroup);
}
}
