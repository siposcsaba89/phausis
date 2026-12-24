#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <model/error.h>
#include <model/look_fit.h>
#include <model/look_library.h>
#include "core/workspace.h"

namespace core
{
template <typename T>
using LookDone = std::function<void(model::Result<T>)>;

/// These functions work in the background, and the completion comes from Workspace::runPending(). Then all loaded photos know the
/// change: unedited ones start with the look that is in use now, and edited ones keep theirs.
void listLooks(Workspace & workspace, LookDone<model::SavedLooks> done);
void useLook(Workspace & workspace, color::ProfileId id, bool is_used, LookDone<void> done);
void renameLook(Workspace & workspace, color::ProfileId id, std::string label, LookDone<void> done);
void deleteLook(Workspace & workspace, color::ProfileId id, LookDone<void> done);
void importLook(Workspace & workspace, std::filesystem::path file, LookDone<model::SavedLook> done);
void exportLook(Workspace & workspace, color::ProfileId id, std::filesystem::path folder, LookDone<std::filesystem::path> done);

struct LookPhotos
{
    std::vector<model::PhotoId> photos; /// or
    std::optional<std::filesystem::path> folder;
    bool with_subfolders = false;
    std::string camera; /// as in Metadata::model
    std::optional<std::string> picture_style; /// empty for photos in which it is unknown
};

struct LearnedLook
{
    size_t found = 0; /// photos in the folder or the list
    model::LookReport report;
    std::optional<model::SavedLook> saved; /// empty when refused
};

/// Starts a job with one item, the folder, and JobResult::learned as its result. A look that is not refused is saved, but not
/// in use. After a cancel there is none. Busy while another look is learned.
model::Result<uint64_t> startLearningLook(Workspace & workspace, LookPhotos photos);

std::filesystem::path defaultLookFolder();
}
