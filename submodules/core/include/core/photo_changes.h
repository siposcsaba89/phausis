#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <vector>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include "core/history.h"
#include "core/mark.h"
#include "core/workspace.h"

namespace core
{
/// One of the functions in commands.h that change a photo.
using PhotoChange = std::function<void(Workspace &, model::PhotoId, Origin, CommandDone)>;

/// These functions start a job for many photos and return its number. The job has a new group, which undoes it as a whole.
/// Only a few photos are loaded at once. A cancel leaves the photos as they are that were changed before.
uint64_t startChange(Workspace & workspace, std::vector<model::PhotoId> photos, Actor actor, PhotoChange change);
/// Copies the settings the photo has now. The job starts when that photo is loaded.
void startCopy(Workspace & workspace, model::PhotoId from, std::vector<model::PhotoId> photos,
    std::set<model::ParamId> settings, Actor actor, std::function<void(model::Result<uint64_t>)> done);

struct MarkPatch
{
    std::optional<int> rating = {};
    std::optional<Flag> flag = {};
};

model::Result<uint64_t> startMarking(Workspace & workspace, std::vector<model::PhotoId> photos, MarkPatch patch);

/// One step back on every photo the group has changed, or its old name for a group of startRenaming() or renamePhoto(). A photo that was
/// changed since then stays as it is, and its result says that nothing changed.
model::Result<uint64_t> startUndo(Workspace & workspace, GroupId group);
/// The same with one step forward.
model::Result<uint64_t> startRedo(Workspace & workspace, GroupId group);
}
