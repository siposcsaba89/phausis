#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <model/error.h>
#include <model/photo.h>
#include "core/edit_files.h"
#include "core/file_system.h"
#include "core/moved_files.h"
#include "core/workspace.h"

namespace core
{
/// Gives a photo and its files another name in the same folder.
struct RenameStep
{
    model::PhotoId photo;
    model::PhotoId new_photo;
    /// The name in between when the two differ only in upper and lower case.
    std::optional<model::PhotoId> by_way_of = {};
    /// Size and time of the photo. When they are others, it stays with StaleRevision.
    std::optional<FileStamp> expected = {};
    /// The same for all steps of a job, which run one after the other. Null for a single photo.
    std::shared_ptr<LostEdits> lost_edits = {};
    bool runs_while_closing = true; /// a photo must not keep a name in between
};

struct RenamedFiles
{
    MovedFiles files;
    FileStamp stamp;
};

void renameFiles(Workspace & workspace, const RenameStep & step, std::function<void(model::Result<RenamedFiles>)> done);

/// Takes back or repeats what a group of startRenaming() or renamePhoto() did.
uint64_t startRenamingStep(Workspace & workspace, GroupId group, bool back);
}
