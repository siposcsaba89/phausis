#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/file_system.h"
#include "core/history.h"
#include "core/mark.h"

namespace core
{
class XmpMarks;

struct SavedEdit
{
    std::vector<HistoryEntry> history; /// empty when the photo has a mark but no edit
    size_t position = 0;
    Mark mark = {};
    std::string unknown_fields = {}; /// as in HistoryEntry
};

/// Finds the edit again after a rename.
struct PhotoFingerprint
{
    std::string name;
    uint64_t size = 0;
    uint64_t start_hash = 0; /// of the first 64 KB

    bool operator==(const PhotoFingerprint &) const = default;
};

struct LoadedEdit
{
    std::optional<SavedEdit> edit;
    std::optional<uint64_t> content; /// identifies what was on the disk, empty without a file
    std::optional<PhotoFingerprint> fingerprint;
    bool read_only = false; /// saved by a newer version
    std::optional<model::Error> problem; /// the edit could not be read
    Mark foreign_mark = {}; /// as EditFiles::foreignMark(), when nothing readable is saved
};

struct SaveResult
{
    uint64_t content = 0;
    /// Another program has changed the file. Then nothing was written.
    std::optional<SavedEdit> external_change;
    std::optional<model::Error> problem; /// a file that cannot be read was in the way
};

struct ListedPhoto
{
    model::PhotoId photo;
    bool has_edit = false; /// or had one that was taken back
    Mark mark = {};
    bool is_edited = false; /// it looks different from the unedited photo
    uint64_t size = 0; /// of the file, 0 when it cannot be read
    int64_t time = 0; /// when it was written, see FileSystem::modified()
    bool has_foreign_mark = false; /// nothing is saved for the photo, so the mark is the one of another program or empty
};

/// The names of saved edits without their photo beside them, in each folder that was read. Reading a large folder only once for
/// many photos saves much time. An edit that is missing here stays where it is, and is found when its photo is loaded.
using LostEdits = std::map<std::filesystem::path, std::vector<std::filesystem::path>>;

/// Files with a saved edit that is on its way to another photo path.
struct EditCopy
{
    struct Original
    {
        std::filesystem::path file;
        std::string text;
    };

    std::filesystem::path file; /// the new one, empty when there is no saved edit
    std::vector<Original> originals; /// the valid one first, then the one it replaces
    std::vector<std::filesystem::path> uncertain; /// they are perhaps of another photo that had the same path
};

struct EditsOfPhoto
{
    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> uncertain; /// as in EditCopy
};

/// Of the raw photos PixelLight reads, in lower case and in the order for the user. DNG is the last one.
std::span<const std::string_view> photoExtensions();
/// A raw photo by its extension. False also for names that no command accepts.
bool isPhotoName(const std::filesystem::path & name);
/// The same for a JPEG. It is a photo only when it belongs to no raw file, see RawNames.
bool isJpegPhotoName(const std::filesystem::path & name);
/// The fallback folder of all PixelLight programs, so that they see the same edits.
std::filesystem::path defaultEditFolder();

/// The only class that knows where edits are stored. In the fallback folder, photos that had the same path at different
/// times, as on a reused memory card, have a file each. For a JPEG it stores only the mark. Calls block, so they belong on a worker. There must be only one
/// call for a photo at a time.
class EditFiles
{
public:
    /// The fallback folder holds the edits of photos in folders that are read-only.
    /// The report gets a file of another program that cannot be read, and the reason. It can come from any thread.
    EditFiles(std::shared_ptr<FileSystem> files, std::filesystem::path fallback_folder,
        std::function<void(const std::filesystem::path &, const std::string &)> report = {});

    model::Result<LoadedEdit> load(const model::PhotoId & photo);
    /// The content is the one of the last load or save.
    model::Result<SaveResult> save(const model::PhotoId & photo, const SavedEdit & edit,
        const std::optional<PhotoFingerprint> & fingerprint, std::optional<uint64_t> content);
    /// What another program has written into an XMP file beside the photo. It counts only while nothing is saved here. Empty when
    /// such a file cannot be read.
    std::optional<Mark> foreignMark(const model::PhotoId & photo);
    /// What copyForMove() would do. Fails with AlreadyExists when there is an edit for the new path.
    model::Result<EditCopy> planMove(const model::PhotoId & from, const model::PhotoId & to, LostEdits * lost_edits = nullptr);
    /// The first step of moving a photo, while its file is still in the old place: gives the new path a copy of the edit,
    /// also of one that cannot be read. Neither function needs the image of the photo.
    model::Result<EditCopy> copyForMove(const model::PhotoId & from, const model::PhotoId & to, LostEdits * lost_edits = nullptr);
    /// When the photo stays.
    model::Result<void> removeCopy(const EditCopy & copy);
    /// When the photo has moved. Returns the files that are still there, because they have changed or cannot be removed.
    std::vector<std::filesystem::path> removeOriginals(const EditCopy & copy);
    /// All files with the edit of this photo.
    model::Result<EditsOfPhoto> filesOf(const model::PhotoId & photo);
    /// The photos directly in a folder, sorted by name. It only gives files back the name that a crash while saving has taken
    /// from them, so an edit whose photo was renamed counts only after the photo was loaded. JPEGs without a raw file are
    /// photos too. Inside a larger listing, exported ones belong to their raw file in the folder around.
    model::Result<std::vector<ListedPhoto>> listPhotos(const std::filesystem::path & folder, bool is_inside = false);
private:
    struct Found
    {
        std::filesystem::path path;
        std::string text;
    };
    struct Places
    {
        std::optional<Found> beside;
        std::optional<Found> fallback;
        std::filesystem::path fallback_path; /// also when there is no file yet

        const std::optional<Found> & current() const;
    };

    /// The edits that surely belong to a photo.
    struct OwnEdits
    {
        std::vector<Found> files; /// the valid one first
        std::vector<std::filesystem::path> uncertain;
    };

    std::filesystem::path besidePhoto(const model::PhotoId & photo) const;
    std::filesystem::path inFallbackFolder(const model::PhotoId & photo, const std::string & photo_key = {}) const;
    std::filesystem::path inFallbackFolder(const model::PhotoId & photo, const PhotoFingerprint & fingerprint) const;
    model::Result<PhotoFingerprint> readFingerprint(const model::PhotoId & photo);
    std::optional<PhotoFingerprint> fingerprint(const model::PhotoId & photo);
    model::Result<OwnEdits> ownEdits(const model::PhotoId & photo, const PhotoFingerprint & fingerprint, LostEdits * lost_edits = nullptr);
    model::Result<std::optional<Found>> read(const std::filesystem::path & path);
    /// Also an edit that a crash while saving has left under its other name.
    model::Result<std::optional<Found>> readBeside(const model::PhotoId & photo);
    /// Not expected means that a list of the folder has no edit beside the photo. That saves looking for the other name.
    model::Result<Places> readPlaces(const model::PhotoId & photo, const std::optional<PhotoFingerprint> & fingerprint,
        bool is_expected_beside = true);
    std::optional<Found> takeFromRenamedPhoto(const model::PhotoId & photo, const PhotoFingerprint & fingerprint,
        LostEdits * lost_edits = nullptr);
    model::Result<std::vector<std::filesystem::path>> findLostEdits(const std::filesystem::path & folder);
    model::Result<std::filesystem::path> moveAside(const std::filesystem::path & path);

    std::shared_ptr<FileSystem> m_files;
    std::filesystem::path m_fallback_folder;
    std::shared_ptr<XmpMarks> m_xmp;
};
}
