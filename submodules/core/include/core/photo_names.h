#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/workspace.h"

namespace core
{
enum class NumberPart
{
    None,
    Original, /// the last digits of the present name
    Counter
};

/// The parts of the new names, such as 2020-08-01_Place_7784. A part that is left out leaves no gap.
struct NamePattern
{
    bool has_date = true;
    std::string place;
    NumberPart number = NumberPart::Original;
    int64_t first_number = 1; /// of the counter
};

struct PhotoToName
{
    model::PhotoId photo;
    std::optional<std::chrono::local_seconds> capture_time = {}; /// when the caller knows it, the photo is not read
};

/// What the new names of a group depend on.
struct NameFacts
{
    struct Photo
    {
        model::PhotoId photo;
        std::optional<std::chrono::local_seconds> capture_time;
        bool is_there = false;
        bool is_unreadable = false;
    };

    std::vector<Photo> photos; /// each once, in the given order
    bool has_times = false; /// the capture times were looked for
    /// For each folder the names in use, also by files other than photos, without extension and as the system compares them.
    /// Those that go away with the photos of the group are not in it.
    std::map<std::filesystem::path, std::set<std::filesystem::path::string_type>> taken;
};

/// Such a photo keeps its name.
enum class NameProblem
{
    None,
    NotFound,
    Unreadable,
    NoCaptureTime,
    NoNumber,
    NotAllowed /// characters, a name the system uses for itself, or too long
};

std::string describe(NameProblem problem);

struct PlannedName
{
    model::PhotoId photo;
    model::PhotoId new_photo; /// the same when nothing changes
    NameProblem problem = NameProblem::None;
    bool has_suffix = false; /// such as " (2)", because the name is taken

    bool isChange() const;
};

/// Changes nothing. The progress is the number of photos that were looked at. The flag stops the work with Cancelled.
void readNameFacts(Workspace & workspace, std::vector<PhotoToName> photos, bool with_times,
    std::shared_ptr<const std::atomic<bool>> stop, std::function<void(size_t)> progress,
    std::function<void(model::Result<NameFacts>)> done);

/// The new names of all photos in their order. It reads nothing, so it is fast enough for every key that is typed. Fails
/// only when no part of the pattern is left. No two photos of a folder get the same name, also with another extension.
model::Result<std::vector<PlannedName>> planNames(const NameFacts & facts, const NamePattern & pattern);

/// Renames the photos of a plan as a job whose group undoes it as a whole, and returns its number. Each photo takes its files
/// with it, as with renamePhoto(). Photos with a problem keep their name and have an error in the job. The names may be
/// swapped between the photos. When a photo cannot get its name, it stays whole and the others go on.
model::Result<uint64_t> startRenaming(Workspace & workspace, const std::vector<PlannedName> & plan);
}
