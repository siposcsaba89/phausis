#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <model/error.h>
#include "core/import_folders.h"
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
struct ImportTarget
{
    std::filesystem::path folder; /// the one with all photos
    std::string format = std::string(DEFAULT_FOLDER_FORMAT);
};

/// What to copy when there is a raw file and a JPEG of a photo. A photo with only one of them is always copied.
enum class PairChoice
{
    Both,
    Raw,
    Jpeg
};

struct FileAmount
{
    size_t files = 0;
    uint64_t bytes = 0;

    void add(uint64_t size);
    FileAmount operator+(const FileAmount & other) const;
    bool operator==(const FileAmount &) const = default;
};

struct NewFiles
{
    FileAmount raws; /// with a JPEG beside them on the source
    FileAmount jpegs; /// with a raw file beside them on the source
    FileAmount alone;

    /// Those that stay on the source with this choice are not in it.
    FileAmount chosen(PairChoice choice) const;
    FileAmount left(PairChoice choice) const;
};

struct ImportDay
{
    std::optional<std::chrono::year_month_day> day; /// empty when the source does not know it
    std::filesystem::path folder; /// where the photos go. Empty without a target
    NewFiles new_files; /// without videos
    FileAmount known; /// imported before, without videos
    FileAmount videos; /// new ones
    FileAmount known_videos;
};

struct ImportCounts
{
    std::vector<ImportDay> days; /// sorted
    FileAmount videos; /// new ones. They stay on the source unless the user wants them
    FileAmount known_videos;
    FileAmount others; /// neither photos nor videos. They always stay
    size_t remembered = 0; /// entries of the store before. With none, the present photos of the user can be read once
    std::vector<std::filesystem::path> unread_folders;

    NewFiles newFiles() const;
    FileAmount known() const;
};

struct ListedImport
{
    SourceFile file;
    bool is_raw = false;
    bool is_video = false;
    bool is_remembered = false; /// there is an entry for it
    bool is_in_folder = false; /// a file with this name and size is in the folder of its day
    size_t photo = 0; /// the same for a raw file and its JPEG
    std::optional<std::chrono::year_month_day> day = {}; /// the one of the raw file

    bool isKnown() const;
};

struct ImportList
{
    std::vector<ListedImport> files; /// raw files, JPEGs and videos
    ImportCounts counts;
};

using StopFlag = std::shared_ptr<const std::atomic<bool>>;

/// Changes nothing. The progress comes several times for each second with everything found so far. The flag, which can be
/// null, ends it with Cancelled, also when the source hangs.
void listImport(Workspace & workspace, std::shared_ptr<ImportSource> source, ImportTarget target, StopFlag stop,
    std::function<void(ImportCounts)> progress, std::function<void(model::Result<ImportList>)> done);
/// Looks again which files are in the folders, after the user has chosen another target.
void changeTarget(Workspace & workspace, ImportList list, ImportTarget target,
    std::function<void(model::Result<ImportList>)> done);

using ImportDays = std::set<std::chrono::year_month_day>;

/// From now on the files of these days that are on the source now count as imported, or not any more. Files that were really
/// imported or are in the collection keep their entries. Returns the number of changed entries. Videos only when they are wanted.
void markDays(Workspace & workspace, const ImportList & list, const ImportDays & days, bool videos, bool imported,
    std::function<void(model::Result<size_t>)> done);

/// All files of a photo on the source. The wanted ones are copied, the others help to find the right name.
struct ImportPhoto
{
    struct File
    {
        SourceFile file;
        bool is_raw = false;
        bool is_video = false;
        bool is_wanted = true;
    };

    std::vector<File> files;
};

struct ImportSelection
{
    std::optional<ImportDays> days = {}; /// empty: all
    bool without_day = false; /// with days, also the files whose day the source does not know
    PairChoice choice = PairChoice::Both;
    bool videos = false;
    bool again = false; /// also what was imported before
};

/// Photos without a wanted file are left out.
std::vector<ImportPhoto> choosePhotos(const ImportList & list, const ImportSelection & selection);
}
