#include "logic/photo_listing.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
#include <core/photo_search.h>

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

/// Only by the names, no file is opened.
void noteJpegs(const fs::path & folder, PhotoListing & listing)
{
    core::DiskFileSystem disk;
    std::vector<fs::path> names = disk.fileNames(folder).value_or(std::vector<fs::path>());
    const auto raws = core::RawNames::read(disk, folder, names, folder != listing.root);
    std::erase_if(names, [](const fs::path & name) { return !core::isJpegName(name); });
    std::unordered_set<Name> jpegs;
    for (const fs::path & name : names)
        jpegs.insert(stemOf(name));
    for (size_t i = listing.have_jpeg.size(); i < listing.photos.size(); ++i)
    {
        const fs::path & photo = listing.photos[i].photo.photo.path;
        listing.have_jpeg.push_back(!core::isJpegName(photo) && jpegs.contains(stemOf(photo)));
    }
    const auto is_hidden = [&](const fs::path & name) {
        const fs::path * raw = raws ? raws->of(name) : nullptr;
        return raw && (!core::isPhotoName(raw->filename()) || (raw->parent_path() != folder && folder == listing.root));
    };
    listing.hidden_jpegs.push_back({folder, size_t(std::ranges::count_if(names, is_hidden))});
}

std::optional<model::Error> addFolder(core::EditFiles & files, core::PhotoCatalogue * catalogue, const fs::path & folder,
    PhotoListing & listing)
{
    listing.folders.push_back(folder);
    auto listed = core::listFolder(files, catalogue, folder, folder != listing.root);
    if (!listed)
        return listed.error();
    std::ranges::move(*listed, std::back_inserter(listing.photos));
    noteJpegs(folder, listing);
    return std::nullopt;
}

/// So that a folder that is not read here keeps what the search has found out about it.
void addKnownInside(core::PhotoCatalogue & catalogue, const std::set<fs::path> & left_out, std::set<fs::path> & existing)
{
    if (left_out.empty())
        return;
    for (const fs::path & known : catalogue.folders())
        for (fs::path around = known; around.has_relative_path(); around = around.parent_path())
            if (left_out.contains(around))
            {
                existing.insert(known);
                break;
            }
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
        if (core::isPhotoName(file.filename()) || core::isJpegName(file.filename()) ||
            core::isSameName(file.extension(), ".xmp"))
            addPlace(places, {file.parent_path(), false});
    return places;
}

void addJpegFolders(std::vector<ListedPlace> & places)
{
    core::DiskFileSystem disk;
    std::vector<ListedPlace> inside;
    for (const ListedPlace & place : places)
        if (!place.with_subfolders)
            for (const fs::path & name : disk.folderNames(place.folder).value_or(std::vector<fs::path>()))
                if (core::isJpegSubfolder(name) || core::isSameName(name, core::EXPORT_SUBFOLDER))
                    inside.push_back({place.folder / name, false});
    for (ListedPlace & place : inside)
        addPlace(places, std::move(place));
}

std::vector<ListedPlace> placesToRead(const std::vector<ListedPlace> & places, const FolderNames & read, bool is_complete)
{
    core::DiskFileSystem disk;
    const auto is_visible = [&](const fs::path & folder) {
        const auto names = disk.subfolders(folder.parent_path());
        return names && std::ranges::any_of(*names, [&](const core::Subfolder & subfolder) {
            return !subfolder.is_hidden && subfolder.name == folder.filename();
        });
    };
    std::vector<ListedPlace> wanted;
    if (is_complete)
    {
        std::ranges::copy_if(places, std::back_inserter(wanted), [&](const ListedPlace & place) {
            return read.contains(place.folder.native()) || (place.with_subfolders &&
                read.contains(place.folder.parent_path().native()) && is_visible(place.folder));
        });
        return wanted;
    }
    std::set<fs::path> folders;
    for (const ListedPlace & place : places)
        if (read.contains(place.folder.native()))
        {
            folders.insert(place.folder);
            if (place.with_subfolders)
                std::ranges::copy_if(read, std::inserter(folders, folders.end()), [&](const fs::path & folder) {
                    return core::isInFolder(place.folder, folder);
                });
        }
    for (const fs::path & folder : folders)
        wanted.push_back({folder, false});
    return wanted;
}

std::vector<fs::path> withoutTidied(const fs::path & folder, std::vector<fs::path> names)
{
    core::DiskFileSystem disk;
    std::erase_if(names, [&](const fs::path & name) {
        if (!core::isJpegSubfolder(name))
            return false;
        const fs::path subfolder = folder / name;
        const auto files = disk.listFiles(subfolder);
        if (!files)
            return false;
        std::vector<fs::path> inside;
        for (const core::ListedFile & file : *files)
            inside.push_back(file.name);
        const auto raws = core::RawNames::read(disk, subfolder, inside);
        const bool has_others = std::ranges::any_of(*files, [&](const core::ListedFile & file) {
            const fs::path * raw = raws && core::isJpegName(file.name) ? raws->of(file.name) : nullptr;
            return file.is_folder || core::isRawName(file.name) ||
                (core::isJpegName(file.name) && (!raw || raw->parent_path() != folder));
        });
        return !has_others && std::ranges::any_of(inside, core::isJpegName);
    });
    return names;
}

std::vector<fs::path> editedPhotosOf(const FolderChanges & changes)
{
    static const fs::path ENDING(".pixellight.json");
    std::vector<fs::path> photos;
    for (const fs::path & file : changes.files)
        if (file.native().ends_with(ENDING.native()))
            photos.push_back(fs::path(file.native().substr(0, file.native().size() - ENDING.native().size())));
    return photos;
}

ListingEnd listPhotos(core::EditFiles & files, core::PhotoCatalogue * catalogue, const ListedPlace & place, PhotoListing & listing,
    const std::function<bool()> & keep_going, const std::function<void()> & on_folder)
{
    std::optional<model::Error> problem = addFolder(files, catalogue, place.folder, listing);
    on_folder();
    if (catalogue && problem && problem->code == model::ErrorCode::NotFound)
    {
        std::error_code ignored;
        if (fs::exists(place.folder.root_path(), ignored))
            catalogue->keepFolders(place.folder, {});
    }
    if (problem || !place.with_subfolders)
        return {std::move(problem), !problem};
    core::DiskFileSystem disk;
    bool is_complete = true;
    std::set<fs::path> existing{place.folder};
    std::set<fs::path> left_out, links;
    std::vector<fs::path> waiting;
    const auto look_into = [&](const fs::path & folder) {
        auto subfolders = disk.subfolders(folder);
        is_complete &= subfolders.has_value();
        if (!subfolders)
            return;
        std::ranges::sort(*subfolders, std::greater(), &core::Subfolder::name);
        for (const core::Subfolder & subfolder : *subfolders)
        {
            const fs::path path = folder / subfolder.name;
            existing.insert(path);
            if (subfolder.is_hidden)
                left_out.insert(path);
            else
                waiting.push_back(path);
            if (subfolder.is_link)
                links.insert(path);
        }
    };
    look_into(place.folder);
    while (!waiting.empty() && keep_going())
    {
        const fs::path folder = std::move(waiting.back());
        waiting.pop_back();
        is_complete &= !addFolder(files, catalogue, folder, listing);
        on_folder();
        if (!links.contains(folder))
            look_into(folder);
    }
    is_complete &= waiting.empty();
    if (catalogue && is_complete)
    {
        addKnownInside(*catalogue, left_out, existing);
        catalogue->keepFolders(place.folder, existing);
    }
    return {std::nullopt, is_complete};
}

std::vector<model::PhotoId> withoutJpegs(std::vector<model::PhotoId> photos)
{
    std::erase_if(photos, [](const model::PhotoId & photo) { return model::isJpegName(photo.path); });
    return photos;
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
