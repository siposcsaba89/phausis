#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>
#include <model/metadata.h>
#include "core/edit_files.h"
#include "core/mark.h"

namespace core
{
/// Changes when the file is written again.
struct PhotoFile
{
    std::filesystem::path path; /// full real path
    uint64_t size = 0;
    int64_t time = 0;

    bool operator==(const PhotoFile &) const = default;
};

/// What the search needs of the raw file.
struct PhotoDetails
{
    std::optional<std::chrono::local_seconds> capture_time;
    std::string camera; /// as in cameraName()
    std::string lens;
    std::optional<int32_t> iso;
    std::optional<double> shutter_seconds;
    std::optional<double> aperture;
    std::optional<double> focal_length;

    bool operator==(const PhotoDetails &) const = default;
};

/// What was found out about a photo before.
struct KnownPhotoFacts
{
    std::optional<PhotoDetails> details; /// empty until the file was read
    bool is_measured = false;
    std::optional<float> sharpness; /// empty also when it was measured in vain

    bool operator==(const KnownPhotoFacts &) const = default;
};

struct CataloguedPhoto
{
    ListedPhoto photo;
    KnownPhotoFacts facts;
};

/// Remembers the listed folders for the search. The files are the truth: everything in it can be found again. A problem
/// looks like an entry that is not there. Calls block, so they belong on a worker, and can come from several at once.
class PhotoCatalogue
{
public:
    virtual ~PhotoCatalogue() = default;

    /// Remembers the photos that are directly in a folder now, and only these. Returns what is known about each.
    virtual std::vector<KnownPhotoFacts> update(const std::filesystem::path & folder, std::span<const ListedPhoto> photos) = 0;
    /// Forgets all folders in this one, and itself, that are not among those that exist.
    virtual void keepFolders(const std::filesystem::path & root, const std::set<std::filesystem::path> & existing) = 0;
    virtual void storeDetails(const PhotoFile & file, const PhotoDetails & details) = 0;
    virtual void storeSharpness(const PhotoFile & file, std::optional<float> sharpness) = 0;
    virtual void storeEdit(const model::PhotoId & photo, bool has_edit, bool is_edited, const Mark & mark) = 0;
    /// Without a new path the photo is gone.
    virtual void move(const std::filesystem::path & photo, const std::filesystem::path & new_photo) = 0;
    virtual std::vector<std::filesystem::path> folders() = 0;
    /// The photos in a folder and everything inside it, or without a folder all.
    virtual std::vector<CataloguedPhoto> find(const std::filesystem::path & root) = 0;
    /// At most this many of them, the newest first.
    virtual std::vector<CataloguedPhoto> findNewest(const std::filesystem::path & root, size_t limit) = 0;
};

/// The maker is left out when the name of the model starts with it.
std::string cameraName(const model::Metadata & metadata);
PhotoDetails detailsOf(const model::Metadata & metadata);
PhotoFile fileOf(const ListedPhoto & photo);
/// Also true for the folder itself.
bool isInFolder(const std::filesystem::path & folder, const std::filesystem::path & path);
}
