#include "logic/gallery.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <iterator>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <core/commands.h>
#include <core/param_list.h>
#include <log/log.h>
#include "logic/folder_tree.h"
#include "logic/messages.h"
#include <logic/photo_bursts.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr size_t MOST_LOADING = 3;
constexpr std::chrono::milliseconds BATCH_TIME{150};
constexpr std::chrono::milliseconds FACTS_PAUSE{500};
constexpr std::chrono::milliseconds MARK_PAUSE{250};
constexpr std::chrono::milliseconds DETAILS_PAUSE{1000};
constexpr std::chrono::milliseconds SHARPNESS_PAUSE{3000}; /// so the photos do not move all the time
constexpr size_t MOST_PREPARED = 5000; /// a larger folder would push everything else out of the cache
constexpr int MOST_TRIES = 4;
constexpr size_t PICTURES_ON_TILE = 4;
constexpr std::chrono::milliseconds FIRST_PAUSE{1000}; /// doubled after every try

std::string toText(const model::ParamValue & value)
{
    return std::visit([]<typename T>(const T & v) {
        if constexpr (std::is_same_v<T, color::ToneCurve>)
        {
            std::string text;
            for (const Eigen::Vector2f & point : v.points)
                text += std::format("({},{})", point.x(), point.y());
            return text;
        }
        else if constexpr (std::is_same_v<T, color::Crop>)
            return std::format("({},{},{},{})", v.x, v.y, v.width, v.height);
        else if constexpr (std::is_same_v<T, model::Spots>)
        {
            std::string text;
            for (const model::Spot & spot : v)
                text += std::format("({},{},{},{},{})", spot.centre.x, spot.centre.y, spot.radius, spot.source.x, spot.source.y);
            return text;
        }
        else if constexpr (std::is_same_v<T, model::LocalAdjustments>)
        {
            std::string text;
            for (const model::LocalAdjustment & adjustment : v)
            {
                if (const auto * linear = std::get_if<model::LinearShape>(&adjustment.shape))
                    text += std::format("(linear,{},{},{},{}", linear->start.x, linear->start.y, linear->end.x, linear->end.y);
                else
                {
                    const auto & radial = std::get<model::RadialShape>(adjustment.shape);
                    text += std::format("(radial,{},{},{},{},{},{},{}", radial.centre.x, radial.centre.y, radial.radius_x, radial.radius_y,
                        radial.angle, radial.feather, radial.outside);
                }
                for (const core::LocalSetting & setting : core::localSettings())
                    text += std::format(",{}", adjustment.settings.*setting.field);
                text += ")";
            }
            return text;
        }
        else
            return std::format("{}", v);
    }, value);
}

std::shared_ptr<const EditLook> lookOf(const core::Document & document)
{
    EditLook look;
    look.request = document.imageRequest({}, ThumbnailLoader::RENDERED_SIZE, model::Priority::VisibleThumbnail);
    look.text = describeLook(look.request);
    return std::make_shared<const EditLook>(std::move(look));
}

std::vector<fs::path> tilesOf(core::FileSystem & disk, const fs::path & folder, const ListFolders & folders)
{
    std::vector<fs::path> tiles;
    for (const fs::path & name : withoutTidied(disk, folder, folders(folder).value_or(std::vector<fs::path>())))
        tiles.push_back(folder / name);
    return tiles;
}

/// The places of many folders, for one question for each photo.
class PlaceSet
{
public:
    explicit PlaceSet(const std::vector<ListedPlace> & places)
    {
        for (const ListedPlace & place : places)
            if (place.with_subfolders)
                m_trees.push_back(place);
            else
                m_folders.insert(place.folder.native());
    }
    bool contains(const fs::path & file) const
    {
        return m_folders.contains(file.parent_path().native()) ||
            std::ranges::any_of(m_trees, [&](const ListedPlace & place) { return place.contains(file); });
    }
private:
    std::vector<ListedPlace> m_trees;
    std::unordered_set<fs::path::string_type> m_folders;
};
}

/// A newer list makes the older ones stop.
struct Gallery::Scan
{
    std::atomic<uint64_t> wanted = 0;
    std::atomic<uint64_t> stopped = 0;

    bool goesOn(uint64_t list) const { return wanted == list && stopped != list; }
};

std::string describeLook(const model::RenderRequest & request)
{
    std::string text = std::format("{};{};{};{}", request.state->process_version,
        color::toString(color::contentId(*request.profile)), request.white_balance.temperature(),
        request.white_balance.tint());
    for (const core::ParamInfo & info : core::paramList())
        if (const auto value = core::storedValue(*request.state, info.id);
            value && *value != model::ParamValue(model::LocalAdjustments())) // the thumbnails from before there were gradients stay
            text += std::format(";{}={}", info.name, toText(*value));
    return text;
}

Gallery::Gallery(core::Workspace & workspace, ThumbnailServices services, Callbacks callbacks) :
    m_workspace(workspace),
    m_callbacks(std::move(callbacks)),
    m_scan(std::make_shared<Scan>()),
    m_loader(std::move(services), m_callbacks.on_ready)
{
    m_post = m_workspace.onMainThread<std::function<void()>>([alive = std::weak_ptr(m_alive)](const auto & function) {
        if (alive.lock())
            function();
    });
    m_subscription = m_workspace.subscribe([this](const core::Event & event) { handle(event); });
}

Gallery::~Gallery()
{
    m_scan->wanted = 0;
    m_alive.reset();
    m_workspace.unsubscribe(m_subscription);
}

void Gallery::openFolder(const fs::path & folder, bool with_subfolders)
{
    m_to_visit.reset();
    m_to_select.clear();
    m_is_only_here = false;
    open(folder, with_subfolders);
}

void Gallery::showPhotos(const fs::path & folder, bool with_subfolders, const fs::path & photo, bool only_here)
{
    m_to_visit.reset();
    m_to_select.clear();
    m_filter = {};
    if (!photo.empty())
        m_to_visit = model::PhotoId{photo};
    m_is_only_here = only_here;
    open(folder, with_subfolders);
}

void Gallery::includeSubfolders(bool with_subfolders, bool only_here)
{
    m_is_only_here = only_here;
    if (!m_folder || (with_subfolders == m_with_subfolders && !m_shows_all))
        return;
    keepSelection();
    open(fs::path(*m_folder), with_subfolders);
}

void Gallery::readAgain()
{
    if (!m_folder || m_shows_all)
        return;
    keepSelection();
    const std::string search = m_search;
    open(fs::path(*m_folder), m_with_subfolders);
    this->search(search);
}

void Gallery::stopReading()
{
    if (!isReadingInside())
        return;
    m_scan->stopped = m_list;
    m_is_stopped = true;
    finishListing(m_list, std::nullopt);
}

void Gallery::keepSelection()
{
    m_to_visit.reset();
    if (current() >= 0)
        m_to_visit = model::PhotoId{m_photos[size_t(current())].stamp.path};
    m_to_select.clear();
    for (const int photo : selection())
        m_to_select.insert(m_photos[size_t(photo)].stamp.path.native());
}

void Gallery::showAll(bool all)
{
    if (!m_folder || all == m_shows_all)
        return;
    keepSelection();
    const std::string search = m_search;
    if (all)
        openAll();
    else
        open(fs::path(*m_folder), m_with_subfolders);
    this->search(search);
}

void Gallery::follow(const model::PhotoId & photo)
{
    if (const auto known = m_by_path.find(photo.path.native());
        known != m_by_path.end() && !m_photos[size_t(known->second)].is_gone)
        return visit(known->second);
    if (m_listing && m_to_visit == photo)
        return;
    m_to_visit = photo;
    m_to_select.clear();
    m_filter = {};
    m_is_only_here = false;
    open(photo.path.parent_path(), false);
}

void Gallery::clear()
{
    ++m_list;
    ++m_view_number;
    m_root.clear();
    m_shows_all = false;
    m_is_stopped = false;
    m_read = std::make_shared<FolderNames>();
    m_tiles.clear();
    m_tile_pictures.clear();
    m_without_pictures.clear();
    m_finds_pictures = false;
    m_tiles_outdated = false;
    ++m_tiles_number;
    m_current_tile = -1;
    m_tile_to_visit.clear();
    m_waiting_roots = 0;
    m_edited.clear();
    m_reorder_at.reset();
    m_holds = 0;
    m_listing = true;
    m_listing_since = std::chrono::steady_clock::now();
    m_is_failed = false;
    m_watch.reset();
    m_changed.clear();
    m_listing_changes = false;
    m_is_list_outdated = false;
    m_hidden_jpegs.clear();
    m_try_later.clear();
    m_gone = 0;
    m_unknown_times = 0;
    m_times_known = false;
    m_photos.clear();
    m_by_path.clear();
    m_search.clear();
    m_selection = {};
    m_groups = {};
    m_lost_position = -1;
    m_wanted.clear();
    m_loading.clear();
    m_failed.clear();
    m_loader.forgetAll();
    reorder();
    m_scan->wanted = m_list;
}

void Gallery::openAll()
{
    clear();
    m_shows_all = true;
    m_drives.run({}, [this, post = m_post, list = m_list, scan = m_scan, catalogue = m_workspace.services().catalogue] {
        std::map<fs::path, PhotoListing> roots;
        std::map<fs::path, std::vector<ListedPlace>> places;
        if (catalogue)
        {
            for (core::CataloguedPhoto & photo : catalogue->find({}))
                roots[photo.photo.photo.path.root_path()].photos.push_back(std::move(photo));
            for (const fs::path & folder : catalogue->folders())
                places[folder.root_path()].push_back({folder, false});
        }
        post([this, list, scan, roots = std::move(roots), places = std::move(places)] {
            if (list != m_list)
                return;
            m_waiting_roots = places.size();
            if (places.empty())
                return finishListing(list, std::nullopt);
            for (const auto & [root, folders] : places)
                m_drives.run(root, [this, post = m_post, disk = m_workspace.services().disk, list, scan, root, folders,
                    listing = roots.contains(root) ? roots.at(root) : PhotoListing()] {
                    if (scan->wanted != list)
                        return;
                    const bool is_there = disk->exists(root);
                    post([this, list, listing = is_there ? listing : PhotoListing(),
                        folders = is_there ? folders : std::vector<ListedPlace>()] { addRoot(list, listing, folders); });
                });
        });
    });
    m_callbacks.on_change();
}

void Gallery::addRoot(uint64_t list, const PhotoListing & listing, const std::vector<ListedPlace> & places)
{
    if (list != m_list)
        return;
    add(list, listing);
    m_changed.insert(m_changed.end(), places.begin(), places.end());
    if (--m_waiting_roots == 0)
        finishListing(list, std::nullopt);
}

void Gallery::open(const fs::path & folder, bool with_subfolders)
{
    clear();
    m_folder = folder;
    m_with_subfolders = with_subfolders;
    m_drives.run(folder, [this, post = m_post, scan = m_scan, list = m_list, folder, with_subfolders,
        watch = m_callbacks.watch, folders = with_subfolders ? ListFolders() : m_callbacks.folders,
        disk = m_workspace.services().disk, files = m_workspace.services().files, catalogue = m_workspace.services().catalogue] {
        using Clock = std::chrono::steady_clock;
        if (scan->wanted != list)
            return;
        PhotoListing listing;
        auto last_post = Clock::now();
        const auto send = [&] {
            post([this, list, listing = std::exchange(listing, {.root = fs::path(listing.root)})] { add(list, listing); });
            last_post = Clock::now();
        };
        const auto real = disk->realPath(folder);
        const ListedPlace place{real.value_or(fs::path()), with_subfolders};
        listing.root = place.folder;
        std::optional<model::Error> problem;
        if (!real)
            problem = model::Error{model::ErrorCode::NotFound, real.error().message};
        else
        {
            post([this, list, root = place.folder] {
                if (list == m_list)
                    m_root = root;
            });
            if (watch)
                post([this, list, watched = watch(place.folder, {.with_subfolders = with_subfolders, .files = true},
                    [this, post, list, place](const FolderChanges & changes) {
                        const std::vector<ListedPlace> places = placesOf(changes, place);
                        const std::vector<fs::path> edited = editedPhotosOf(changes);
                        const bool other_folders = !changes.folders.empty();
                        if (!places.empty() || !edited.empty() || other_folders)
                            post([this, list, places, edited, other_folders] { noteChanges(list, places, edited, other_folders); });
                    })] {
                    if (list == m_list)
                        m_watch = watched;
                });
            if (folders)
                post([this, list, tiles = tilesOf(*disk, place.folder, folders)] { setTiles(list, tiles); });
            problem = listPhotos(*disk, *files, catalogue.get(), place, listing, [&] { return scan->goesOn(list); }, [&] {
                if (Clock::now() - last_post > BATCH_TIME)
                    send();
            }).problem;
        }
        send();
        post([this, list, problem] { finishListing(list, problem); });
    });
    m_callbacks.on_change();
}

void Gallery::add(uint64_t list, const PhotoListing & listing)
{
    if (list != m_list || !m_listing)
        return;
    noteFolders(listing);
    for (const core::CataloguedPhoto & photo : listing.photos)
        if (!m_by_path.contains(photo.photo.photo.path.native()))
            append(photo);
    noteJpegs(listing);
    if (!listing.photos.empty())
        reorder();
    m_callbacks.on_change();
}

void Gallery::noteFolders(const PhotoListing & listing)
{
    for (const fs::path & folder : listing.folders)
        m_read->insert(folder.native());
}

void Gallery::setTiles(uint64_t list, const std::vector<fs::path> & folders)
{
    if (list != m_list)
        return;
    const int cursor = std::exchange(m_current_tile, -1);
    const fs::path visited = cursor >= 0 ? m_tiles[size_t(cursor)].path : m_tile_to_visit;
    std::vector<FolderTile> tiles;
    for (const fs::path & folder : folders)
    {
        const auto known = std::ranges::find(m_tiles, folder, &FolderTile::path);
        if (known != m_tiles.end())
        {
            tiles.push_back(std::move(*known));
            continue;
        }
        const std::string name = folderLabel(folder);
        tiles.push_back({folder, name, sortName(name)});
        m_without_pictures.insert(folder);
    }
    std::ranges::sort(tiles, {}, [](const FolderTile & tile) { return std::tie(tile.sort_name, tile.name); });
    m_tiles = std::move(tiles);
    ++m_tiles_number;
    if (!visited.empty())
        visitFolder(visited);
    m_tile_to_visit.clear();
    if (cursor >= 0 && m_current_tile < 0)
        m_current_tile = std::min(cursor, int(m_tiles.size()) - 1);
    if (!m_listing)
        findTilePictures();
    m_callbacks.on_change();
}

void Gallery::findTilePictures()
{
    const auto catalogue = m_workspace.services().catalogue;
    if (!catalogue || m_without_pictures.empty())
        return;
    m_finds_pictures = true;
    m_drives.run({}, [this, post = m_post, scan = m_scan, list = m_list, catalogue,
        folders = std::exchange(m_without_pictures, {})] {
        using Clock = std::chrono::steady_clock;
        std::vector<TilePictures> found;
        auto last_post = Clock::now();
        for (const fs::path & folder : folders)
        {
            if (scan->wanted != list)
                return;
            std::vector<catalog::FileStamp> photos;
            for (const core::CataloguedPhoto & photo : catalogue->findNewest(folder, PICTURES_ON_TILE))
                photos.push_back(core::fileOf(photo.photo));
            found.push_back({folder, std::move(photos)});
            if (Clock::now() - last_post < BATCH_TIME)
                continue;
            post([this, list, found = std::exchange(found, {})] { setTilePictures(list, found); });
            last_post = Clock::now();
        }
        post([this, list, found = std::move(found)] {
            setTilePictures(list, found);
            if (list == m_list)
                m_finds_pictures = false;
        });
    });
}

void Gallery::setTilePictures(uint64_t list, const std::vector<TilePictures> & found)
{
    if (list != m_list)
        return;
    std::unordered_map<fs::path::string_type, FolderTile *> tiles;
    for (FolderTile & tile : m_tiles)
        tiles[tile.path.native()] = &tile;
    for (const TilePictures & pictures : found)
        if (const auto tile = tiles.find(pictures.folder.native()); tile != tiles.end())
            for (const catalog::FileStamp & photo : pictures.photos)
            {
                m_tile_pictures.push_back(photo);
                tile->second->pictures.push_back(-int(m_tile_pictures.size()));
            }
    m_callbacks.on_change();
}

void Gallery::noteJpegs(const PhotoListing & listing)
{
    for (const auto & [folder, count] : listing.hidden_jpegs)
        m_hidden_jpegs[folder] = count;
    for (size_t i = 0; i < listing.photos.size(); ++i)
        if (const auto photo = m_by_path.find(listing.photos[i].photo.photo.path.native());
            photo != m_by_path.end() && i < listing.have_jpeg.size())
            m_photos[size_t(photo->second)].has_jpeg = listing.have_jpeg[i];
}

void Gallery::append(const core::CataloguedPhoto & listed)
{
    const catalog::FileStamp file = core::fileOf(listed.photo);
    const int index = int(m_photos.size());
    GalleryPhoto & photo = m_photos.emplace_back(file);
    photo.is_edited = listed.photo.is_edited;
    photo.mark = listed.photo.mark;
    m_by_path[file.path.native()] = index;
    setFacts(index, listed.facts);
    if (m_to_select.erase(file.path.native()) > 0)
        m_selection.add(index);
    if (m_to_visit && m_to_visit->path == file.path)
    {
        m_selection.visit(index);
        m_to_visit.reset();
    }
    leaveTile();
    m_workspace.noteForeignMark(listed.photo);
    if (const core::Document * document = m_workspace.find(listed.photo.photo))
        refresh(*document);
}

void Gallery::finishListing(uint64_t list, const std::optional<model::Error> & error)
{
    if (list != m_list || !m_listing)
        return;
    m_listing = false;
    m_to_visit.reset();
    m_to_select.clear();
    m_is_failed = error.has_value();
    if (m_is_failed)
        m_callbacks.on_problem(couldNotOpenFolder(*m_folder, *error));
    else
        logging::info("{} {}: {} photos, {:.0f} ms", m_shows_all ? "All photos" :
            "Folder " + logging::quotedFolder(*m_folder), m_is_stopped ? "stopped" : "opened", m_photos.size(), std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - m_listing_since).count());
    if (m_unknown_times == 0)
        reorder();
    m_callbacks.on_change();
    findTilePictures();
    listChanges();
}

void Gallery::noteChanges(uint64_t list, const std::vector<ListedPlace> & places, const std::vector<fs::path> & edited, bool other_folders)
{
    if (list != m_list)
        return;
    m_tiles_outdated |= other_folders || !places.empty();
    for (const fs::path & photo : edited)
        if (m_by_path.contains(photo.native()) && !m_workspace.find({photo}))
        {
            m_edited.insert(photo.native());
            addPlace(m_changed, {photo.parent_path(), false});
        }
    for (const ListedPlace & place : places)
        addPlace(m_changed, place);
    listChanges();
}

void Gallery::listChanges()
{
    const bool with_tiles = m_tiles_outdated && !m_with_subfolders && !m_shows_all;
    if (m_listing || m_listing_changes || (m_changed.empty() && !with_tiles))
        return;
    m_listing_changes = true;
    m_tiles_outdated = false;
    const fs::path first = m_changed.empty() ? m_root : m_changed.front().folder;
    m_drives.run(first, [this, post = m_post, scan = m_scan, list = m_list, disk = m_workspace.services().disk,
        files = m_workspace.services().files, catalogue = m_workspace.services().catalogue, changed = std::exchange(m_changed, {}),
        root = m_root, with_subfolders = m_with_subfolders || m_shows_all, shows_all = m_shows_all, read = m_read, is_complete = !m_is_stopped,
        folders = with_tiles ? m_callbacks.folders : ListFolders()]() mutable {
        if (with_subfolders)
            addJpegFolders(*disk, changed);
        if (!shows_all)
            changed = placesToRead(*disk, changed, *read, is_complete);
        if (folders)
            post([this, list, tiles = tilesOf(*disk, root, folders)] { setTiles(list, tiles); });
        PhotoListing listing;
        listing.root = root;
        std::vector<ListedPlace> known;
        for (const ListedPlace & place : changed)
        {
            const ListingEnd end = listPhotos(*disk, *files, catalogue.get(), place, listing, [&] { return scan->wanted == list; }, [] {});
            if (end.is_complete || (end.problem && end.problem->code == model::ErrorCode::NotFound))
                known.push_back(place);
        }
        post([this, list, known = std::move(known), listing = std::move(listing)] { merge(list, known, listing); });
    });
}

void Gallery::merge(uint64_t list, const std::vector<ListedPlace> & places, const PhotoListing & listing)
{
    if (list != m_list)
        return;
    m_listing_changes = false;
    if (std::exchange(m_is_list_outdated, false))
        return noteChanges(list, places);
    noteFolders(listing);
    const PlaceSet place_set(places);
    std::erase_if(m_hidden_jpegs, [&](const auto & entry) { return place_set.contains(entry.first / "x"); });
    std::vector<catalog::FileStamp> stamps;
    std::unordered_set<fs::path::string_type> listed;
    for (const core::CataloguedPhoto & photo : listing.photos)
    {
        stamps.push_back(core::fileOf(photo.photo));
        listed.insert(stamps.back().path.native());
    }
    std::vector<KnownPhoto> known;
    for (size_t i = 0; i < m_photos.size(); ++i)
    {
        const catalog::FileStamp & file = m_photos[i].stamp;
        if (!m_photos[i].is_gone && (listed.contains(file.path.native()) ||
            place_set.contains(file.path)))
            known.push_back({int(i), &file});
    }
    const ListChanges changes = compareLists(known, stamps);
    for (const KnownPhoto & photo : known)
        if (GalleryPhoto & same = m_photos[size_t(photo.photo)]; same.is_failed && !same.is_arriving)
            ++same.version;
    for (const auto & [photo, file] : changes.renamed)
        rename(photo, listing.photos[file].photo);
    for (const auto & [photo, file] : changes.changed)
        replace(photo, listing.photos[file]);
    for (const size_t file : changes.added)
    {
        const auto old = m_by_path.find(stamps[file].path.native());
        if (old != m_by_path.end())
        {
            m_photos[size_t(old->second)].is_gone = false;
            --m_gone;
            replace(old->second, listing.photos[file]);
        }
        else
        {
            append(listing.photos[file]);
            m_photos.back().is_arriving = true;
        }
    }
    remove(changes.removed);
    for (const core::CataloguedPhoto & now : listing.photos)
    {
        m_workspace.noteForeignMark(now.photo);
        const auto known_photo = m_by_path.find(now.photo.photo.path.native());
        if (known_photo == m_by_path.end() || m_workspace.find(now.photo.photo))
            continue;
        GalleryPhoto & photo = m_photos[size_t(known_photo->second)];
        photo.mark = now.photo.mark;
        const bool was_changed = m_edited.erase(now.photo.photo.path.native()) > 0;
        if (was_changed || photo.is_edited != now.photo.is_edited)
        {
            photo.is_edited = now.photo.is_edited;
            photo.look.reset();
            ++photo.version;
        }
    }
    noteJpegs(listing);
    reorder();
    m_callbacks.on_change();
    listChanges();
}

void Gallery::followFile(const core::Event & event)
{
    m_is_list_outdated = m_listing_changes;
    const auto known = m_by_path.find(event.photo.path.native());
    if (known == m_by_path.end() || m_photos[size_t(known->second)].is_gone)
        return;
    const int index = known->second;
    catalog::FileStamp file = m_photos[size_t(index)].stamp;
    file.path = event.new_photo.path;
    const auto other = m_by_path.find(file.path.native());
    const bool is_known = other != m_by_path.end() && !m_photos[size_t(other->second)].is_gone;
    const bool is_inside = ListedPlace{m_root, m_with_subfolders}.contains(file.path) &&
        (!m_is_stopped || m_read->contains(file.path.parent_path().native()));
    if (event.type == core::EventType::PhotoMoved && (m_shows_all || is_inside) && !is_known)
        rename(index, {event.new_photo, false, m_photos[size_t(index)].mark, m_photos[size_t(index)].is_edited, file.size, file.time});
    else
        remove({index});
    reorder();
    schedule();
    m_callbacks.on_change();
}

void Gallery::replace(int index, const core::CataloguedPhoto & listed)
{
    GalleryPhoto & photo = m_photos[size_t(index)];
    photo.stamp = core::fileOf(listed.photo);
    photo.has_no_preview = false;
    photo.is_arriving = true;
    photo.tries = 0;
    ++photo.version;
    m_try_later.erase(index);
    setFacts(index, listed.facts);
}

void Gallery::rename(int index, const core::ListedPhoto & listed)
{
    const catalog::FileStamp file = core::fileOf(listed);
    GalleryPhoto & photo = m_photos[size_t(index)];
    m_by_path.erase(photo.stamp.path.native());
    m_by_path[file.path.native()] = index;
    const ListedFile named(file);
    photo.stamp = named.stamp;
    photo.name = named.name;
    photo.sort_name = named.sort_name;
    photo.is_edited |= listed.is_edited;
    photo.mark = listed.mark;
    photo.look.reset();
    photo.is_arriving = true;
    photo.tries = 0;
    if (!photo.details)
        readFacts(index);
}

void Gallery::setFacts(int index, const core::KnownPhotoFacts & facts)
{
    GalleryPhoto & photo = m_photos[size_t(index)];
    photo.is_measured = facts.is_measured;
    photo.sharpness = facts.sharpness;
    if (facts.details)
        setDetails(index, facts.details);
    else
        readFacts(index);
}

void Gallery::setDetails(int index, const std::optional<core::PhotoDetails> & details)
{
    GalleryPhoto & photo = m_photos[size_t(index)];
    if (!details)
        return;
    photo.details = details;
    photo.capture_time = details->capture_time;
}

void Gallery::remove(const std::vector<int> & photos)
{
    for (const int index : photos)
    {
        m_photos[size_t(index)].is_gone = true;
        m_try_later.erase(index);
        std::erase(m_wanted, index);
        ++m_gone;
    }
    if (m_holds > 0 && current() >= 0 && m_photos[size_t(current())].is_gone)
        m_selection.choose(current());
    deselect([this](int photo) { return m_photos[size_t(photo)].is_gone; });
}

void Gallery::readFacts(int index)
{
    ++m_unknown_times;
    m_loader.readFacts({{m_list, index, m_photos[size_t(index)].stamp}});
}

bool Gallery::tryLater(int index)
{
    GalleryPhoto & photo = m_photos[size_t(index)];
    if (!photo.is_arriving || photo.tries >= MOST_TRIES)
        return photo.is_arriving = false;
    m_try_later[index] = std::chrono::steady_clock::now() + FIRST_PAUSE * (1 << photo.tries++);
    return true;
}

void Gallery::search(const std::string & text)
{
    if (text == m_search)
        return;
    if (text.empty() != m_search.empty())
        ++m_tiles_number;
    m_search = text;
    if (!text.empty())
        m_current_tile = -1;
    ++m_view_number;
    reorder();
    m_callbacks.on_change();
}

void Gallery::filter(const core::PhotoFilter & filter)
{
    if (filter == m_filter)
        return;
    m_filter = filter;
    ++m_view_number;
    reorder();
    m_callbacks.on_change();
}

const core::PhotoFilter & Gallery::filter() const
{
    return m_filter;
}

bool Gallery::showsAll() const
{
    return m_shows_all;
}

void Gallery::setSharpness(const fs::path & file, std::optional<float> sharpness)
{
    const auto known = m_by_path.find(file.native());
    if (known == m_by_path.end())
        return;
    GalleryPhoto & photo = m_photos[size_t(known->second)];
    photo.is_measured = true;
    photo.sharpness = sharpness;
    if (m_sort.by == SortBy::Sharpness)
        reorderSoon(SHARPNESS_PAUSE);
}

std::vector<model::PhotoId> Gallery::unmeasured() const
{
    return unmeasured(m_shown);
}

std::vector<model::PhotoId> Gallery::unmeasured(const std::vector<int> & photos) const
{
    std::vector<model::PhotoId> result;
    for (const int photo : photos)
        if (!m_photos[size_t(photo)].is_measured && !m_photos[size_t(photo)].isJpeg())
            result.push_back({m_photos[size_t(photo)].stamp.path});
    return result;
}

bool Gallery::isSharpest(int photo) const
{
    const PhotoGroup * group = groupOf(photo);
    return group && m_photos[size_t(photo)].sharpness && unmeasured(group->photos).empty() &&
        sharpestOf(group->photos, [this](int other) -> const ListedFile & { return m_photos[size_t(other)]; }) == photo;
}

size_t Gallery::unknownCount() const
{
    return m_unknown_times;
}

bool Gallery::isFiltered(int index) const
{
    const GalleryPhoto & photo = m_photos[size_t(index)];
    if (m_filter.isEmpty())
        return false;
    return !m_filter.matches({.photo = {photo.stamp.path}, .mark = photo.mark, .is_edited = photo.is_edited},
        photo.details ? &*photo.details : nullptr);
}

void Gallery::reorderSoon(std::chrono::milliseconds pause)
{
    if (m_holds > 0)
    {
        m_is_order_outdated = true;
        return;
    }
    const core::Time due = std::max(std::chrono::steady_clock::now(), m_ordered_at + pause);
    m_reorder_at = m_reorder_at ? std::min(*m_reorder_at, due) : due;
}

void Gallery::sort(const PhotoSort & sort)
{
    if (sort == m_sort)
        return;
    m_sort = sort;
    ++m_view_number;
    reorder();
    m_callbacks.on_change();
}

void Gallery::holdOrder()
{
    if (m_holds++ > 0)
        return;
    m_is_order_outdated = m_reorder_at.has_value();
    m_reorder_at.reset();
}

void Gallery::releaseOrder()
{
    if (m_holds == 0 || --m_holds > 0 || !m_is_order_outdated)
        return;
    deselect([this](int photo) { return isFiltered(photo); });
    reorder();
    m_callbacks.on_change();
}

void Gallery::reorder()
{
    m_is_order_outdated = m_holds > 0;
    if (m_holds > 0)
        std::erase_if(m_shown, [this](int photo) { return m_photos[size_t(photo)].is_gone; });
    else
        m_shown = orderOf(m_photos, m_sort, m_search, [this](int photo) { return !m_photos[size_t(photo)].is_gone && !isFiltered(photo); });
    m_reorder_at.reset();
    m_ordered_at = std::chrono::steady_clock::now();
    m_times_known |= !m_listing && m_unknown_times == 0;
    arrange();
}

void Gallery::arrange()
{
    m_groups.arrange(m_shown, findBursts(), [this](const std::vector<int> & photos) { return bestIn(photos); },
        [this](int photo) { return isSelected(photo); });
    m_positions.assign(m_photos.size(), -1);
    for (size_t i = 0; i < entries().size(); ++i)
        m_positions[size_t(entries()[i])] = int(i);
    for (const int photo : m_shown)
        if (positionOf(photo) < 0 && isSelected(photo))
            m_selection.replace(photo, groupOf(photo)->top);
    m_selection.keep(entries());
    if (const int lost = std::exchange(m_lost_position, -1); lost >= 0 && current() < 0 && m_current_tile < 0 && !entries().empty())
        m_selection.choose(entries()[std::min(size_t(lost), entries().size() - 1)]);
    m_days.clear();
    if (m_times_known && m_sort.by == SortBy::Time)
        m_days = daysOf(int(entries().size()), [this](int position) -> const ListedFile & {
            return m_photos[size_t(entries()[size_t(position)])];
        }, m_root);
    for (PhotoDay & day : m_days)
        for (int position = day.first; position < day.first + day.count; ++position)
            if (const PhotoGroup * group = groupOf(entries()[size_t(position)]); group && !group->is_open)
                day.hidden += int(group->photos.size()) - 1;
    ++m_order_number;
}

std::vector<std::vector<int>> Gallery::findBursts() const
{
    if (!m_grouping.is_on || !m_times_known || m_sort.by != SortBy::Time)
        return {};
    std::vector<BurstPhoto> photos;
    for (const int index : m_shown)
        if (const GalleryPhoto & photo = m_photos[size_t(index)]; photo.capture_time && photo.details && !photo.details->camera.empty())
            photos.push_back({index, *photo.capture_time, photo.details->camera, photo.folder()});
    return burstsOf(photos, m_grouping.longest_pause);
}

int Gallery::bestIn(const std::vector<int> & photos) const
{
    return bestOf(photos, [this](int photo) -> const ListedFile & { return m_photos[size_t(photo)]; });
}

void Gallery::deselect(const std::function<bool(int)> & is_gone)
{
    const int position = positionOf(current());
    m_selection.remove(is_gone, entries());
    if (position >= 0 && current() < 0)
        m_lost_position = position;
}

void Gallery::reveal(int photo)
{
    const PhotoGroup * group = groupOf(photo);
    if (!group || group->is_open || photo == group->top)
        return;
    m_groups.open(*group);
    arrange();
}

const std::vector<int> & Gallery::entries() const
{
    return m_groups.entries();
}

const PhotoGroup * Gallery::groupOf(int photo) const
{
    return m_groups.groupOf(photo);
}

const PhotoGrouping & Gallery::grouping() const
{
    return m_grouping;
}

void Gallery::group(const PhotoGrouping & grouping)
{
    if (grouping == m_grouping)
        return;
    m_grouping = grouping;
    arrange();
    m_callbacks.on_change();
}

void Gallery::toggleGroup(int photo)
{
    const PhotoGroup * group = groupOf(photo);
    if (!group)
        return;
    if (group->is_open)
    {
        const int top = bestIn(group->photos);
        for (const int other : group->photos)
            if (isSelected(other))
                m_selection.replace(other, top);
        m_groups.close(*group, top);
    }
    else
        m_groups.open(*group);
    arrange();
    m_callbacks.on_change();
}

void Gallery::takeGroupApart(int photo)
{
    const PhotoGroup * group = groupOf(photo);
    if (!group)
        return;
    m_groups.takeApart(*group);
    arrange();
    m_callbacks.on_change();
}

void Gallery::selectGroup(int photo)
{
    const PhotoGroup * group = groupOf(photo);
    if (!group || !group->is_open)
        return;
    m_selection.choose(group->photos.front());
    for (const int other : group->photos)
        m_selection.add(other);
    leaveTile();
    m_callbacks.on_change();
}

const std::optional<fs::path> & Gallery::folder() const
{
    return m_folder;
}

bool Gallery::hasSubfolders() const
{
    return m_with_subfolders;
}

bool Gallery::isOnlyHere() const
{
    return m_is_only_here;
}

bool Gallery::isReadingInside() const
{
    return m_listing && m_with_subfolders && !m_shows_all;
}

bool Gallery::isStopped() const
{
    return m_is_stopped;
}

size_t Gallery::readFolderCount() const
{
    return m_read->size();
}

std::vector<fs::path> Gallery::readFolders() const
{
    std::vector<fs::path> folders(m_read->begin(), m_read->end());
    std::ranges::sort(folders);
    return folders;
}

const std::vector<FolderTile> & Gallery::tiles() const
{
    static const std::vector<FolderTile> NONE;
    return m_search.empty() ? m_tiles : NONE;
}

uint64_t Gallery::tilesNumber() const
{
    return m_tiles_number;
}

const fs::path & Gallery::root() const
{
    return m_root;
}

bool Gallery::isListing() const
{
    return m_listing;
}

bool Gallery::isFailed() const
{
    return m_is_failed;
}

const std::vector<GalleryPhoto> & Gallery::photos() const
{
    return m_photos;
}

size_t Gallery::count() const
{
    return m_photos.size() - m_gone;
}

size_t Gallery::hiddenJpegs() const
{
    size_t count = m_filter.is_jpeg == false ? size_t(std::ranges::count_if(m_photos, [](const GalleryPhoto & photo) {
        return photo.isJpeg() && !photo.is_gone;
    })) : 0;
    if (m_shows_all)
        return count;
    for (const size_t jpegs : m_hidden_jpegs | std::views::values)
        count += jpegs;
    return count;
}

bool Gallery::hasPairedJpegs() const
{
    return !m_shows_all && std::ranges::any_of(m_photos, [](const GalleryPhoto & photo) { return photo.has_jpeg && !photo.is_gone; });
}

const std::vector<int> & Gallery::shown() const
{
    return m_shown;
}

const std::vector<PhotoDay> & Gallery::days() const
{
    return m_days;
}

uint64_t Gallery::listNumber() const
{
    return m_list;
}

uint64_t Gallery::orderNumber() const
{
    return m_order_number;
}

uint64_t Gallery::viewNumber() const
{
    return m_view_number;
}

int Gallery::positionOf(int photo) const
{
    return photo < 0 || size_t(photo) >= m_positions.size() ? -1 : m_positions[size_t(photo)];
}

const std::string & Gallery::searchText() const
{
    return m_search;
}

const PhotoSort & Gallery::sorting() const
{
    return m_sort;
}

int Gallery::current() const
{
    return m_selection.current();
}

int Gallery::currentTile() const
{
    return m_current_tile;
}

void Gallery::visitTile(int tile)
{
    m_to_visit.reset();
    m_to_select.clear();
    m_tile_to_visit.clear();
    m_selection.choose(-1);
    m_current_tile = tile;
    m_callbacks.on_change();
}

void Gallery::visitFolder(const fs::path & folder)
{
    const auto tile = std::ranges::find_if(tiles(), [&](const FolderTile & other) {
        return isSamePath(other.path.filename(), folder.filename());
    });
    if (tile != tiles().end())
        visitTile(int(tile - tiles().begin()));
    else
        m_tile_to_visit = folder;
}

bool Gallery::isSelected(int photo) const
{
    return m_selection.contains(photo);
}

size_t Gallery::selectedCount() const
{
    return m_selection.count();
}

std::vector<int> Gallery::selection() const
{
    std::vector<int> photos;
    std::ranges::copy_if(entries(), std::back_inserter(photos), [this](int photo) { return isSelected(photo); });
    return photos;
}

std::vector<int> Gallery::selectionWithGroups() const
{
    return m_groups.withHidden(selection());
}

void Gallery::leaveTile()
{
    if (current() >= 0)
        m_current_tile = -1;
}

void Gallery::select(int photo)
{
    const bool changes = photo != current() || selectedCount() > 1;
    m_selection.choose(photo);
    reveal(photo);
    leaveTile();
    if (changes)
        m_callbacks.on_change();
}

void Gallery::visit(int photo)
{
    const bool changes = photo != current();
    m_selection.visit(photo);
    reveal(photo);
    leaveTile();
    if (changes)
        m_callbacks.on_change();
}

void Gallery::toggle(int photo)
{
    m_selection.toggle(photo, entries());
    leaveTile();
    m_callbacks.on_change();
}

void Gallery::selectTo(int photo, bool keeps_others)
{
    m_selection.extendTo(photo, entries(), keeps_others);
    leaveTile();
    m_callbacks.on_change();
}

void Gallery::selectAll()
{
    m_selection.chooseAll(entries());
    leaveTile();
    m_callbacks.on_change();
}

void Gallery::selectDay(const PhotoDay & day, bool keeps_others)
{
    if (!std::ranges::contains(m_days, day))
        return;
    m_selection.chooseRange(entries()[size_t(day.first)], entries()[size_t(day.first + day.count - 1)], entries(), keeps_others);
    leaveTile();
    m_callbacks.on_change();
}

bool Gallery::isDaySelected(const PhotoDay & day) const
{
    const auto first = entries().begin() + day.first;
    return std::all_of(first, first + day.count, [this](int photo) { return isSelected(photo); });
}

Gallery::Selected Gallery::selected() const
{
    return {m_selection, m_current_tile};
}

void Gallery::change(const Selected & selected)
{
    if (selected.photos == m_selection && selected.tile == m_current_tile)
        return;
    m_selection = selected.photos;
    m_current_tile = selected.tile;
    leaveTile();
    m_callbacks.on_change();
}

void Gallery::restore(const Selected & before)
{
    Selected selected = before;
    selected.photos.remove([this](int photo) { return m_photos[size_t(photo)].is_gone; }, entries());
    selected.photos.keep(entries());
    change(selected);
}

void Gallery::selectSince(const Selected & before, const std::vector<int> & photos, bool keeps_others)
{
    Selected selected = before;
    selected.photos.keep(entries());
    if (positionOf(selected.photos.current()) < 0)
        selected.photos.choose(-1);
    selected.photos.chooseThese(photos, keeps_others);
    if (selected.photos.current() >= 0)
        selected.tile = -1;
    change(selected);
}

std::optional<int> Gallery::neighbour(int step) const
{
    const int position = positionOf(current());
    if (position < 0 || position + step < 0 || position + step >= int(entries().size()))
        return std::nullopt;
    return entries()[size_t(position + step)];
}

void Gallery::want(std::vector<int> photos)
{
    if (photos == m_wanted)
        return;
    m_wanted = std::move(photos);
    schedule();
}

void Gallery::prepareThumbnails(bool is_allowed)
{
    if (is_allowed && !m_listing && std::exchange(m_prepared_order, m_order_number) != m_order_number)
    {
        std::vector<catalog::FileStamp> files;
        for (const int index : m_shown)
            if (const GalleryPhoto & photo = m_photos[size_t(index)]; !photo.is_edited && !photo.has_no_preview && !photo.is_arriving &&
                files.size() < MOST_PREPARED)
                files.push_back(photo.stamp);
        m_loader.prepare(std::move(files));
    }
    m_loader.allowPreparing(is_allowed);
}

bool Gallery::isPrepared() const
{
    return m_shows_all || (m_prepared_order == m_order_number && m_loader.isPrepared());
}

void Gallery::schedule()
{
    std::vector<ThumbnailJob> jobs;
    for (const int index : m_wanted)
    {
        if (index < 0)
        {
            jobs.push_back({{m_list, index, 0}, m_tile_pictures[size_t(-1 - index)], nullptr, true});
            continue;
        }
        const GalleryPhoto & photo = m_photos[size_t(index)];
        if ((photo.is_edited || photo.has_no_preview) && !photo.look)
            loadLook(index);
        else
            jobs.push_back({{m_list, index, photo.version}, photo.stamp, photo.look});
    }
    m_loader.want(std::move(jobs));
}

void Gallery::loadLook(int index)
{
    if (m_loading.size() >= MOST_LOADING || !m_loading.insert(index).second)
        return;
    const model::PhotoId id{m_photos[size_t(index)].stamp.path};
    core::load(m_workspace, id, [this, alive = std::weak_ptr(m_alive), list = m_list, index, id](const auto & result) {
        if (!alive.lock() || list != m_list)
            return;
        m_loading.erase(index);
        if (const core::Document * document = result ? m_workspace.find(id) : nullptr)
            refresh(*document);
        else
        {
            m_failed.push_back({{list, index, m_photos[size_t(index)].version}, std::unexpected(result ?
                model::Error{model::ErrorCode::IoFailure, "the photo was released"} : result.error())});
            std::erase(m_wanted, index);
        }
        schedule();
        m_callbacks.on_change();
    });
}

void Gallery::refresh(const core::Document & document, bool is_new_edit)
{
    const auto known = m_by_path.find(document.photo().path.native());
    if (known == m_by_path.end())
        return;
    GalleryPhoto & photo = m_photos[size_t(known->second)];
    const bool was_rendered = photo.is_edited || photo.has_no_preview;
    photo.is_edited = document.isEdited();
    photo.mark = document.mark();
    std::shared_ptr<const EditLook> look = photo.is_edited || photo.has_no_preview ? lookOf(document) : nullptr;
    const bool first_look = was_rendered && !photo.look && look && !is_new_edit;
    const bool same_look = photo.look && look ? photo.look->text == look->text : first_look || (!was_rendered && !look);
    photo.look = std::move(look);
    if (!same_look)
        ++photo.version;
}

void Gallery::handle(const core::Event & event)
{
    if (event.type == core::EventType::PhotoMoved || event.type == core::EventType::PhotoRemoved)
        return followFile(event);
    if (event.type == core::EventType::ProfilesChanged)
    {
        for (GalleryPhoto & photo : m_photos)
            if (std::exchange(photo.look, nullptr))
                ++photo.version;
    }
    else if (event.type == core::EventType::EditChanged || event.type == core::EventType::ImageChanged ||
             event.type == core::EventType::ExternalChange || event.type == core::EventType::MarkChanged)
    {
        const core::Document * document = m_workspace.find(event.photo);
        if (!document || !m_by_path.contains(event.photo.path.native()))
            return;
        refresh(*document, event.type == core::EventType::EditChanged);
        if (!m_filter.isEmpty() || m_sort.by == SortBy::Rating)
            reorderSoon(MARK_PAUSE);
    }
    else
        return;
    schedule();
    m_callbacks.on_change();
}

void Gallery::update()
{
    const core::Time now = std::chrono::steady_clock::now();
    std::vector<FactsResult> found;
    if (m_facts_at <= now && m_loader.hasFacts())
    {
        found = m_loader.takeFacts();
        m_facts_at = now + FACTS_PAUSE;
    }
    for (const FactsResult & result : found)
    {
        if (result.list != m_list)
            continue;
        setDetails(result.photo, result.details);
        --m_unknown_times;
    }
    const bool is_due = std::erase_if(m_try_later, [&](const auto & entry) {
        if (entry.second > now)
            return false;
        GalleryPhoto & photo = m_photos[size_t(entry.first)];
        ++photo.version;
        if (!photo.details)
            readFacts(entry.first);
        return true;
    }) > 0;
    const bool changes_order = m_reorder_at && *m_reorder_at <= now;
    if (found.empty() && !is_due && !changes_order)
        return;
    if (changes_order)
    {
        deselect([this](int photo) { return isFiltered(photo); });
        reorder();
    }
    else if (!found.empty() && m_unknown_times == 0 && m_sort.by != SortBy::Name)
        reorder();
    else if (!found.empty() && m_filter.needsDetails())
        reorderSoon(DETAILS_PAUSE);
    m_callbacks.on_change();
}

std::optional<core::Time> Gallery::nextDeadline() const
{
    std::optional<core::Time> next = m_reorder_at;
    if (m_loader.hasFacts())
        next = std::min(next.value_or(m_facts_at), m_facts_at);
    for (const core::Time time : m_try_later | std::views::values)
        next = std::min(next.value_or(time), time);
    return next;
}

std::vector<ThumbnailResult> Gallery::takeThumbnails(size_t limit)
{
    std::vector<ThumbnailResult> results = std::exchange(m_failed, {});
    std::ranges::move(m_loader.take(limit), std::back_inserter(results));
    bool changed = false;
    std::erase_if(results, [&](const ThumbnailResult & result) {
        if (result.id.list != m_list)
            return true;
        if (result.id.photo < 0)
            return false;
        GalleryPhoto & photo = m_photos[size_t(result.id.photo)];
        if (result.id.version != photo.version)
            return true;
        photo.is_failed = !result.thumbnail;
        if (!photo.is_failed)
            photo.is_arriving = false;
        else if (tryLater(result.id.photo))
            return false;
        if (!result.has_no_preview || photo.has_no_preview)
            return false;
        photo.has_no_preview = true;
        ++photo.version;
        changed = true;
        return true;
    });
    if (changed)
        schedule();
    return results;
}

bool Gallery::hasThumbnails() const
{
    return !m_failed.empty() || m_loader.hasThumbnails();
}

bool Gallery::isIdle() const
{
    return !m_listing && !m_listing_changes && !m_finds_pictures && !m_reorder_at && m_loading.empty() && m_failed.empty() && m_loader.isIdle();
}
}
