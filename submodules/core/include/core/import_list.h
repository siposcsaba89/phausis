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
#include "core/import_folders.h"
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
struct ImportTarget
{
    std::filesystem::path folder; /// the one with all photos
    std::string format = std::string(DEFAULT_FOLDER_FORMAT);
    bool offers_lost = false; /// files that were imported before, but are not in the folder of their day any more, count as new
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
    FileAmount lost; /// imported before, but not in the folder of their day. Without videos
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
    bool is_in_folder = false; /// a file with this name, size and time is in the folder of its day
    size_t photo = 0; /// the same for a raw file and its JPEG
    std::optional<std::chrono::year_month_day> day = {}; /// the one of the raw file
    bool is_offered_again = false; /// although it is remembered, see ImportTarget::offers_lost

    bool isKnown() const;
};

struct ImportList
{
    std::vector<ListedImport> files; /// raw files, JPEGs and videos
    ImportCounts counts;
};

/// A raw file with its JPEG, or one file alone.
struct SourcePhoto
{
    size_t photo = 0; /// as in ListedImport
    std::vector<size_t> files; /// of the list, the raw file first
};

/// For each day in the order they were taken. Without a day are those whose day the source does not know.
std::map<std::optional<std::chrono::year_month_day>, std::vector<SourcePhoto>> photosByDay(const ImportList & list);

using StopFlag = std::shared_ptr<const std::atomic<bool>>;

/// Changes nothing. The progress comes several times for each second with everything found so far. The flag, which can be
/// null, ends it with Cancelled, also when the source hangs.
void listImport(Workspace & workspace, std::shared_ptr<ImportSource> source, ImportTarget target, StopFlag stop,
    std::function<void(ImportCounts)> progress, std::function<void(model::Result<ImportList>)> done);
/// Looks again which files are in the folders, after the user has chosen another target.
void changeTarget(Workspace & workspace, ImportList list, ImportTarget target,
    std::function<void(model::Result<ImportList>)> done);

using ImportDays = std::set<std::chrono::year_month_day>;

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
    std::optional<std::set<size_t>> photos = {}; /// of these days only these, as in ListedImport. Empty: all
    std::set<size_t> left_out = {}; /// photos that are not wanted
    PairChoice choice = PairChoice::Both;
    bool videos = false;
    bool again = false; /// also what was imported before

    bool contains(const ListedImport & file) const; /// looks only at the day and the photo
};

/// Photos without a wanted file are left out.
std::vector<ImportPhoto> choosePhotos(const ImportList & list, const ImportSelection & selection);

/// From now on these photos count as imported, or not any more, always with all their files. Those without a day are left out.
/// Files that were really imported or are in the collection keep their entries. Returns the number of changed entries. Of the
/// rest of the selection only the videos matter.
void markPhotos(Workspace & workspace, const ImportList & list, const ImportSelection & selection, bool imported,
    std::function<void(model::Result<size_t>)> done);
}
