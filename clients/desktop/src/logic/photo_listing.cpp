#include "logic/photo_listing.h"

#include <algorithm>
#include <map>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <core/jpeg_pairs.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
using Name = fs::path::string_type;

Name stemOf(const fs::path & file)
{
    Name stem = file.stem().native();
    for (auto & c : stem)
        if (c >= 'A' && c <= 'Z')
            c = Name::value_type(c - 'A' + 'a');
    return stem;
}

std::unordered_multiset<Name> stemsIn(const fs::path & folder, bool (*has_kind)(const fs::path &))
{
    std::unordered_multiset<Name> stems;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (has_kind(it->path()))
            stems.insert(stemOf(it->path()));
    return stems;
}

/// Only by the names, no file is opened.
void noteJpegs(const fs::path & folder, PhotoListing & listing)
{
    const std::unordered_multiset<Name> jpegs = stemsIn(folder, core::isJpegName);
    for (size_t i = listing.have_jpeg.size(); i < listing.photos.size(); ++i)
        listing.have_jpeg.push_back(jpegs.contains(stemOf(listing.photos[i].photo.path)));
    std::unordered_multiset<Name> raws;
    if (!jpegs.empty())
        raws = stemsIn(folder, core::isRawName);
    if (!jpegs.empty() && folder != listing.root && (core::isSameName(folder.filename(), JPEG_FOLDER) ||
            core::isSameName(folder.filename(), EXPORT_FOLDER)))
        raws.merge(stemsIn(folder.parent_path(), core::isRawName));
    listing.lone_jpegs.push_back({folder, size_t(std::ranges::count_if(jpegs, [&](const Name & jpeg) {
        return !raws.contains(jpeg);
    }))});
}

std::optional<model::Error> listFolder(core::EditFiles & files, const fs::path & folder, PhotoListing & listing)
{
    auto listed = files.listPhotos(folder);
    if (!listed)
        return listed.error();
    for (core::ListedPhoto & photo : *listed)
    {
        std::error_code error;
        const fs::directory_entry entry(photo.photo.path, error);
        const uint64_t size = error ? 0 : entry.file_size(error);
        const int64_t time = error ? 0 : entry.last_write_time(error).time_since_epoch().count();
        listing.stamps.push_back({photo.photo.path, error ? 0 : size, error ? 0 : time});
        listing.photos.push_back(std::move(photo));
    }
    noteJpegs(folder, listing);
    return std::nullopt;
}
}

bool ListedPlace::contains(const fs::path & file) const
{
    if (!with_subfolders)
        return file.parent_path() == folder;
    return std::mismatch(folder.begin(), folder.end(), file.begin(), file.end()).first == folder.end();
}

void addPlace(std::vector<ListedPlace> & places, ListedPlace place)
{
    const auto covers = [](const ListedPlace & a, const ListedPlace & b) {
        return a == b || (a.with_subfolders && a.contains(b.folder));
    };
    if (std::ranges::any_of(places, [&](const ListedPlace & other) { return covers(other, place); }))
        return;
    std::erase_if(places, [&](const ListedPlace & other) { return covers(place, other); });
    places.push_back(std::move(place));
}

std::vector<ListedPlace> placesOf(const FolderChanges & changes, const ListedPlace & watched)
{
    if (changes.lost_track)
        return {watched};
    std::vector<ListedPlace> places;
    if (watched.with_subfolders)
        for (const fs::path & folder : changes.folders)
            addPlace(places, {folder, true});
    for (const fs::path & file : changes.files)
        if (core::isPhotoName(file.filename()) || core::isJpegName(file.filename()))
            addPlace(places, {file.parent_path(), false});
    return places;
}

ListingEnd listPhotos(core::EditFiles & files, const ListedPlace & place, PhotoListing & listing,
    const std::function<bool()> & keep_going, const std::function<void()> & on_folder)
{
    std::optional<model::Error> problem = listFolder(files, place.folder, listing);
    on_folder();
    if (problem || !place.with_subfolders)
        return {std::move(problem), !problem};
    bool is_complete = true;
    std::error_code error;
    fs::recursive_directory_iterator it(place.folder, fs::directory_options::skip_permission_denied, error);
    for (const fs::recursive_directory_iterator end; !error && it != end && keep_going(); it.increment(error))
    {
        std::error_code ignored;
        if (!it->is_directory(ignored))
            continue;
        is_complete &= !listFolder(files, it->path(), listing);
        on_folder();
    }
    return {std::nullopt, is_complete && !error};
}

ListChanges compareLists(std::span<const KnownPhoto> known, std::span<const catalog::FileStamp> listed)
{
    using Content = std::pair<uint64_t, int64_t>;
    struct Same
    {
        std::vector<int> removed;
        std::vector<size_t> added;
    };
    ListChanges changes;
    std::unordered_map<fs::path::string_type, const KnownPhoto *> by_path;
    for (const KnownPhoto & photo : known)
        by_path[photo.file->path.native()] = &photo;
    std::map<Content, Same> moved;
    std::vector<size_t> added;
    for (size_t i = 0; i < listed.size(); ++i)
    {
        const auto same = by_path.find(listed[i].path.native());
        if (same == by_path.end())
        {
            added.push_back(i);
            moved[{listed[i].size, listed[i].time}].added.push_back(i);
            continue;
        }
        if (*same->second->file != listed[i])
            changes.changed.push_back({same->second->photo, i});
        by_path.erase(same);
    }
    std::vector<int> removed;
    for (const KnownPhoto & photo : known)
        if (by_path.contains(photo.file->path.native()))
        {
            removed.push_back(photo.photo);
            moved[{photo.file->size, photo.file->time}].removed.push_back(photo.photo);
        }
    for (const auto & [content, same] : moved)
        if (same.removed.size() == 1 && same.added.size() == 1 && content.first > 0)
        {
            changes.renamed.push_back({same.removed.front(), same.added.front()});
            std::erase(removed, same.removed.front());
            std::erase(added, same.added.front());
        }
    changes.added = std::move(added);
    changes.removed = std::move(removed);
    return changes;
}
}
