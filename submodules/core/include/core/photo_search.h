#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <model/error.h>
#include "core/edit_files.h"
#include "core/photo_catalogue.h"
#include "core/photo_filter.h"
#include "core/workspace.h"

namespace core
{
/// As EditFiles::listPhotos(), and tells the catalogue. Without a catalogue nothing more is known about the photos.
model::Result<std::vector<CataloguedPhoto>> listFolder(EditFiles & files, PhotoCatalogue * catalogue,
    const std::filesystem::path & folder, bool is_inside);

enum class SortBy
{
    Time,
    Name,
    Rating,
    Sharpness
};

struct PhotoSearch
{
    std::optional<std::filesystem::path> folder; /// a full real path. Without it all folders in the catalogue
    bool with_subfolders = false;
    std::optional<std::vector<std::filesystem::path>> known_in; /// without a folder: only those inside these
    std::string name; /// a part of the file name, capital letters do not matter
    PhotoFilter filter;
    SortBy sort_by = SortBy::Time;
    bool descending = false; /// photos without a value are always last
};

struct PhotoSearchResult
{
    std::vector<CataloguedPhoto> photos;
    size_t searched = 0;
    size_t unread = 0; /// there was no time for them, the next search goes on
    size_t unreadable = 0;
};

/// Lists the folders again, so changes on the disk are seen, and reads what is not known about the photos for this long.
void searchPhotos(Workspace & workspace, PhotoSearch search, std::chrono::milliseconds longest_reading,
    std::function<void(model::Result<PhotoSearchResult>)> done);

/// Gets every score as soon as it is known, on the main thread. Empty also for a photo that cannot be read.
using ScoreFound = std::function<void(const PhotoFile & file, std::optional<float> sharpness)>;

/// Starts a job that calculates the sharpness of photos and keeps it in the catalogue. It works behind everything else.
model::Result<uint64_t> startMeasuring(Workspace & workspace, std::vector<model::PhotoId> photos, ScoreFound on_score = {});
}
