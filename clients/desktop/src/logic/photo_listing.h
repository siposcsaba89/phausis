#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>
#include <catalog/photo_cache.h>
#include <core/edit_files.h>
#include <core/file_system.h>
#include <core/photo_catalogue.h>
#include <model/error.h>

namespace desktop
{
/// What happened in a watched folder. The paths start with the one that is watched.
struct FolderChanges
{
    std::vector<std::filesystem::path> files; /// new, written, renamed (both names) or removed
    std::vector<std::filesystem::path> folders; /// new, renamed or removed
    bool lost_track = false; /// there were too many, or the folder itself is gone
};

struct WatchOptions
{
    bool with_subfolders = false;
    bool files = false; /// not only folders
};

/// Watches as long as the result exists. Opening it can block, so it belongs on a worker. Null when this folder cannot be
/// watched. The function comes from another thread, and once for many changes.
using WatchFolder = std::function<std::shared_ptr<void>(const std::filesystem::path & folder, WatchOptions options,
    std::function<void(FolderChanges)> on_change)>;

/// A folder alone or with everything inside.
struct ListedPlace
{
    std::filesystem::path folder;
    bool with_subfolders = false;

    bool contains(const std::filesystem::path & file) const;
    bool operator==(const ListedPlace &) const = default;
};

using FolderNames = std::unordered_set<std::filesystem::path::string_type>;

/// Adds a place unless it is covered already, and removes those it covers.
void addPlace(std::vector<ListedPlace> & places, ListedPlace place);
/// Where photos can have changed, or their stars in an XMP file. Other files change nothing.
std::vector<ListedPlace> placesOf(const FolderChanges & changes, const ListedPlace & watched);
/// The folders for JPEGs inside those places, because a raw file decides which JPEGs there are photos of their own.
void addJpegFolders(core::FileSystem & disk, std::vector<ListedPlace> & places);
/// The places that a list takes changes from: the folders it has read, and when it is complete also new ones in them that are not
/// hidden. After a stop nothing below a folder is read again that was not read before.
std::vector<ListedPlace> placesToRead(core::FileSystem & disk, const std::vector<ListedPlace> & places, const FolderNames & read,
    bool is_complete);
/// Leaves out a folder for JPEGs when all in it belong to raw files of the folder around, because the gallery shows them there.
std::vector<std::filesystem::path> withoutTidied(core::FileSystem & disk, const std::filesystem::path & folder,
    std::vector<std::filesystem::path> names);
/// The photos whose saved edit was written or removed.
std::vector<std::filesystem::path> editedPhotosOf(const FolderChanges & changes);

struct PhotoListing
{
    std::vector<core::CataloguedPhoto> photos;
    std::vector<bool> have_jpeg; /// a JPEG with the same name is beside the raw photo
    /// JPEGs of raw files that are not listed, for each folder that was read.
    std::vector<std::pair<std::filesystem::path, size_t>> hidden_jpegs;
    std::vector<std::filesystem::path> folders;
    std::filesystem::path root; /// in a folder "JPEG" or "jpg" below it, the raw files are in the folder around
};

struct ListingEnd
{
    std::optional<model::Error> problem; /// with the folder itself, not with those inside
    bool is_complete = false;
};

/// Reads until keep_going gives false. Leaves out hidden folders, but not when the place itself is one. After each folder it
/// calls on_folder, which can take the photos found so far. The catalogue is optional and gets what was found.
ListingEnd listPhotos(core::FileSystem & disk, core::EditFiles & files, core::PhotoCatalogue * catalogue, const ListedPlace & place,
    PhotoListing & listing, const std::function<bool()> & keep_going, const std::function<void()> & on_folder);

struct KnownPhoto
{
    int photo = 0;
    const catalog::FileStamp * file = nullptr;
};

struct ListChanges
{
    std::vector<size_t> added; /// indices of the listed files
    std::vector<std::pair<int, size_t>> renamed; /// a known photo and its new file
    std::vector<std::pair<int, size_t>> changed; /// the same name with another content
    std::vector<int> removed;

    bool operator==(const ListChanges &) const = default;
};

/// JPEGs can only be viewed, so nothing that edits or exports gets them.
std::vector<model::PhotoId> withoutJpegs(std::vector<model::PhotoId> photos);

/// A file that is gone and a new one with the same size and time are one file with a new name or folder.
ListChanges compareLists(std::span<const KnownPhoto> known, std::span<const catalog::FileStamp> listed);
}
