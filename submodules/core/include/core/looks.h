#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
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
/// The mark is as in LookLibrary::importFile().
void importLook(Workspace & workspace, std::filesystem::path file, LookDone<model::SavedLook> done, std::string mark = {});
void exportLook(Workspace & workspace, color::ProfileId id, std::filesystem::path folder, LookDone<std::filesystem::path> done);

struct LookPhotos
{
    std::vector<model::PhotoId> photos; /// or
    std::optional<std::filesystem::path> folder;
    bool with_subfolders = false;
};

inline constexpr std::string_view UNKNOWN_STYLE = "unknown";

/// Which photos a look is learned from. Without both the most used camera and style that has enough photos.
struct LookWish
{
    std::optional<std::string> camera; /// as in Metadata::model
    std::optional<std::string> picture_style; /// or UNKNOWN_STYLE for photos in which it is not known
    std::string label = {}; /// of the look. Without it a usual one in English
};

struct CheckedLookPhotos
{
    size_t found = 0; /// photos in the folder or the list
    model::LookSurvey survey;
};

struct LearnedLook
{
    size_t found = 0;
    std::optional<model::LookGroup> group; /// it was learned from. Empty when no photos fit
    std::optional<color::ProfileInfo> present; /// the look that its photos start with now
    model::LookReport report; /// with the photos that the choice has left out
    std::optional<model::SavedLook> saved; /// empty when refused
};

/// Both start a job with one item, the folder, and are Busy while another one runs.
/// JobResult::checked says which looks can be learned from the photos.
model::Result<uint64_t> startCheckingLookPhotos(Workspace & workspace, LookPhotos photos);
/// JobResult::learned is the result. A look that is not refused is saved, but not in use. After a cancel there is none.
model::Result<uint64_t> startLearningLook(Workspace & workspace, LookPhotos photos, LookWish wish = {});

std::filesystem::path defaultLookFolder();
}
