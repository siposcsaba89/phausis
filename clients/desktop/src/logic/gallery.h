#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <core/photo_filter.h>
#include <core/workspace.h>
#include "logic/drive_threads.h"
#include <logic/photo_days.h>
#include <logic/photo_groups.h>
#include "logic/photo_listing.h"
#include "logic/photo_order.h"
#include "logic/photo_selection.h"
#include "logic/texts.h"
#include "logic/thumbnail_loader.h"

namespace desktop
{
struct GalleryPhoto : ListedFile
{
    using ListedFile::ListedFile;

    bool is_edited = false;
    std::optional<core::PhotoDetails> details; /// empty until they are known
    bool is_measured = false; /// the sharpness, perhaps in vain
    int version = 1; /// of its look, grows with every edit
    bool has_no_preview = false; /// then it is rendered like an edited one
    std::shared_ptr<const EditLook> look; /// empty until the edit was loaded
    bool has_jpeg = false; /// with the same name beside it
    bool is_gone = false; /// from the disk
    bool is_failed = false; /// the last try to read it
    bool is_arriving = false; /// perhaps it is still being copied, so it is read again some times
    int tries = 0;

    /// Without a raw file, so it can only be viewed.
    bool isJpeg() const { return model::isJpegName(stamp.path); }
};

/// A subfolder of the shown folder. It is no photo, so nothing that is done with photos concerns it.
struct FolderTile
{
    std::filesystem::path path;
    std::string name;
    std::string sort_name;
    std::vector<int> pictures; /// for want(), below zero. Nobody has read those that are not in the cache
};

/// Photos taken quickly one after the other, see burstsOf().
struct PhotoGrouping
{
    bool is_on = false;
    std::chrono::seconds longest_pause{1};

    bool operator==(const PhotoGrouping &) const = default;
};

using ListFolders = std::function<model::Result<std::vector<std::filesystem::path>>(const std::filesystem::path & folder)>;

/// The photos of a folder in the order they are shown, and their thumbnails. Photos are named by an index that stays the
/// same until another folder is opened. Changes on the disk appear by themselves. Belongs to the main thread, and must end before the workspace.
class Gallery
{
public:
    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(Message)> on_problem; /// for the user
        std::function<void()> on_ready; /// from any thread: update() has something to do
        WatchFolder watch = {}; /// optional
        ListFolders folders = {}; /// the names of those in a folder that get tiles, optional. Runs on a worker
    };

    Gallery(core::Workspace & workspace, ThumbnailServices services, Callbacks callbacks);
    ~Gallery();
    Gallery(const Gallery &) = delete;
    Gallery & operator=(const Gallery &) = delete;

    void openFolder(const std::filesystem::path & folder, bool with_subfolders = false);
    /// Opens a folder and selects these photos in it. The first one is the current one. See isOnlyHere() for the last value.
    void showPhotos(const std::filesystem::path & folder, bool with_subfolders, const std::vector<std::filesystem::path> & photos,
        bool only_here = false);
    /// Reads the folder again and keeps the selection.
    void includeSubfolders(bool with_subfolders, bool only_here = false);
    void readAgain();
    /// What was found stays. Until the folder is read again, the list takes changes only from the folders it has read.
    void stopReading();
    /// Makes the photo of the editor the current one. If it is not in the gallery, its folder is opened.
    void follow(const model::PhotoId & photo);
    /// Shows the photos of all folders in the catalogue, or the folder again. Keeps the search and the selection.
    void showAll(bool all);
    void search(const std::string & text);
    void filter(const core::PhotoFilter & filter);
    void sort(const PhotoSort & sort);
    void group(const PhotoGrouping & grouping);
    /// Until releaseOrder() no photo moves, comes or is filtered out. Only those that are gone from the disk leave. When the
    /// current one does, its neighbour becomes the only selected photo. Each call needs its own releaseOrder().
    void holdOrder();
    /// When the current photo does not fit the filter any more, its neighbour becomes the current one.
    void releaseOrder();

    /// Null before the first folder. It stays while all photos are shown.
    const std::optional<std::filesystem::path> & folder() const;
    /// Its real path, empty until it is known.
    const std::filesystem::path & root() const;
    bool showsAll() const;
    bool hasSubfolders() const;
    /// With or without subfolders was chosen for this folder, whatever the settings say.
    bool isOnlyHere() const;
    bool isListing() const;
    /// Goes through subfolders now, which can take long.
    bool isReadingInside() const;
    bool isStopped() const;
    size_t readFolderCount() const;
    /// Sorted, so the shown folder is the first one.
    std::vector<std::filesystem::path> readFolders() const;
    /// Of the shown folder without the photos in its subfolders. A text search hides them.
    const std::vector<FolderTile> & tiles() const;
    uint64_t tilesNumber() const;
    /// The folder could not be opened.
    bool isFailed() const;
    /// Also those that are gone.
    const std::vector<GalleryPhoto> & photos() const;
    /// Without those that are gone.
    size_t count() const;
    /// JPEGs that the user cannot see: the filter leaves them out, or they belong to a raw file that is not shown.
    size_t hiddenJpegs() const;
    bool hasPairedJpegs() const;
    /// All that fit the filter and the search, also the hidden ones of closed groups.
    const std::vector<int> & shown() const;
    /// The shown photos in the grid, with one for each closed group.
    const std::vector<int> & entries() const;
    /// Null when the photo is in none. There are only groups while days() are there too.
    const PhotoGroup * groupOf(int photo) const;
    /// Opens the group of a photo or closes it. A closed one has its best photo on top, which is selected when another one of it was.
    void toggleGroup(int photo);
    /// Until another folder is opened.
    void takeGroupApart(int photo);
    void selectGroup(int photo);
    /// Of its group. False while the sharpness of another one can still be calculated.
    bool isSharpest(int photo) const;
    /// Of the entries. Empty when they are not sorted by time, and until all capture times are known for the first time.
    const std::vector<PhotoDay> & days() const;
    /// Another one for each opened folder.
    uint64_t listNumber() const;
    /// Grows when the entries or their order change.
    uint64_t orderNumber() const;
    /// Grows when the user asked for other photos, or for another order.
    uint64_t viewNumber() const;
    /// The place among the entries, or -1.
    int positionOf(int photo) const;
    const std::string & searchText() const;
    const core::PhotoFilter & filter() const;
    const PhotoSort & sorting() const;
    const PhotoGrouping & grouping() const;
    /// For the sharpness that was calculated for a photo.
    void setSharpness(const std::filesystem::path & photo, std::optional<float> sharpness);
    /// The shown raw photos without one.
    std::vector<model::PhotoId> unmeasured() const;
    std::vector<model::PhotoId> unmeasured(const std::vector<int> & photos) const;
    /// Photos whose data is still being read. No filter for it finds them.
    size_t unknownCount() const;

    /// The one photo that is meant when there can be only one, or -1. It can be a photo that the search hides.
    int current() const;
    /// The tile that has the cursor, or -1. There is no current photo meanwhile.
    int currentTile() const;
    void visitTile(int tile);
    /// The same as soon as there is a tile for this folder.
    void visitFolder(const std::filesystem::path & folder);
    /// The current photo is always one of them.
    bool isSelected(int photo) const;
    size_t selectedCount() const;
    /// In the order they are shown. Of a closed group only the photo on top.
    std::vector<int> selection() const;
    /// The same with all photos of closed groups.
    std::vector<int> selectionWithGroups() const;
    /// Only this one. A closed group opens when the photo is hidden in it, also for the next one.
    void select(int photo);
    /// Makes it the current one. The others stay selected when it is one of them.
    void visit(int photo);
    void toggle(int photo);
    /// Selects all from the photo that was chosen last.
    void selectTo(int photo, bool keeps_others);
    void selectAll();
    /// Does nothing when the day has changed meanwhile.
    void selectDay(const PhotoDay & day, bool keeps_others);
    bool isDaySelected(const PhotoDay & day) const;
    struct Selected
    {
        PhotoSelection photos;
        int tile = -1;
    };
    Selected selected() const;
    void restore(const Selected & before);
    void selectSince(const Selected & before, const std::vector<int> & photos, bool keeps_others);
    /// Of the current photo, among the entries. Empty at the end.
    std::optional<int> neighbour(int step) const;

    /// The photos without a thumbnail that are needed now, the most important first, and pictures of tiles. All others are dropped.
    void want(std::vector<int> photos);
    /// Lets the thumbnails of the other shown photos be made for later, or stops that. Edited photos are left out, because
    /// they need the graphics chip.
    void prepareThumbnails(bool is_allowed);
    /// Nothing is left to prepare.
    bool isPrepared() const;
    /// Takes what the threads have found out.
    void update();
    /// When update() must be called without another reason.
    std::optional<core::Time> nextDeadline() const;
    /// Results for a look that is not the current one are left out. Those for a tile have its number and version 0.
    std::vector<ThumbnailResult> takeThumbnails(size_t limit);
    bool hasThumbnails() const;
    bool isIdle() const;
private:
    struct Scan;

    /// Forgets all photos and starts another list.
    void clear();
    void open(const std::filesystem::path & folder, bool with_subfolders);
    struct TilePictures
    {
        std::filesystem::path folder;
        std::vector<catalog::FileStamp> photos;
    };
    void setTiles(uint64_t list, const std::vector<std::filesystem::path> & folders);
    void setTilePictures(uint64_t list, const std::vector<TilePictures> & found);
    void findTilePictures();
    void openAll();
    void addRoot(uint64_t list, const PhotoListing & listing, const std::vector<ListedPlace> & places);
    void keepSelection();
    void add(uint64_t list, const PhotoListing & listing);
    void append(const core::CataloguedPhoto & listed);
    void replace(int photo, const core::CataloguedPhoto & listed);
    void rename(int photo, const core::ListedPhoto & listed);
    /// Reads them from the photo when they are not known.
    void setFacts(int photo, const core::KnownPhotoFacts & facts);
    void setDetails(int photo, const std::optional<core::PhotoDetails> & details);
    void remove(const std::vector<int> & photos);
    void readFacts(int photo);
    void finishListing(uint64_t list, const std::optional<model::Error> & error);
    void noteChanges(uint64_t list, const std::vector<ListedPlace> & places, const std::vector<std::filesystem::path> & edited = {},
        bool other_folders = false);
    void listChanges();
    void noteJpegs(const PhotoListing & listing);
    void noteFolders(const PhotoListing & listing);
    /// PixelLight itself has moved the photo or put it into the recycle bin, and the disk tells the same later.
    void followFile(const core::Event & event);
    void merge(uint64_t list, const std::vector<ListedPlace> & places, const PhotoListing & listing);
    /// True when the failed photo is read again later.
    bool tryLater(int photo);
    void reorder();
    /// Forms the groups of the shown photos, and with them the entries and the days.
    void arrange();
    std::vector<std::vector<int>> findBursts() const;
    int bestIn(const std::vector<int> & photos) const;
    /// Opens the closed group that hides the photo.
    void reveal(int photo);
    /// When no selected photo is left, the one at the place of the current one follows it, after the next arrange() at the latest.
    void deselect(const std::function<bool(int)> & is_gone);
    /// Something about the photos has changed. Many changes lead to one new order.
    void reorderSoon(std::chrono::milliseconds pause);
    bool isFiltered(int photo) const;
    void handle(const core::Event & event);
    void refresh(const core::Document & document, bool is_new_edit = false);
    void loadLook(int photo);
    void schedule();
    void leaveTile();
    void change(const Selected & selected);

    core::Workspace & m_workspace;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); /// for calls that can come after the end
    int m_subscription = 0;
    std::shared_ptr<Scan> m_scan;
    std::function<void(std::function<void()>)> m_post; /// for other threads

    std::optional<std::filesystem::path> m_folder;
    std::filesystem::path m_root; /// its real path, empty until it is known
    uint64_t m_list = 0;
    bool m_listing = false;
    std::chrono::steady_clock::time_point m_listing_since;
    bool m_with_subfolders = false;
    bool m_is_only_here = false;
    bool m_is_stopped = false;
    std::shared_ptr<FolderNames> m_read = std::make_shared<FolderNames>(); /// changed only while no thread has it
    std::vector<FolderTile> m_tiles;
    std::vector<catalog::FileStamp> m_tile_pictures; /// number -1 is the first one
    std::set<std::filesystem::path> m_without_pictures; /// tiles whose pictures were not looked for yet
    bool m_finds_pictures = false;
    bool m_tiles_outdated = false;
    uint64_t m_tiles_number = 0;
    int m_current_tile = -1;
    std::filesystem::path m_tile_to_visit;
    bool m_shows_all = false;
    size_t m_waiting_roots = 0; /// drives whose photos are not added yet
    bool m_is_failed = false;
    std::shared_ptr<void> m_watch;
    std::vector<ListedPlace> m_changed; /// not listed again yet
    std::unordered_set<std::filesystem::path::string_type> m_edited; /// their saved edit has changed on the disk
    bool m_listing_changes = false;
    bool m_is_list_outdated = false; /// the one that is being read
    std::map<std::filesystem::path, size_t> m_hidden_jpegs; /// by folder
    std::map<int, core::Time> m_try_later;
    size_t m_gone = 0;
    size_t m_unknown_times = 0;
    std::vector<GalleryPhoto> m_photos;
    std::unordered_map<std::filesystem::path::string_type, int> m_by_path;
    std::vector<int> m_shown;
    PhotoGrouping m_grouping;
    PhotoGroups m_groups;
    std::vector<int> m_positions; /// among the entries
    int m_lost_position = -1; /// of the current photo that has gone with the last one
    std::vector<PhotoDay> m_days;
    bool m_times_known = false; /// stays when more photos come
    uint64_t m_order_number = 0;
    uint64_t m_view_number = 0;
    std::string m_search;
    core::PhotoFilter m_filter;
    PhotoSort m_sort;
    core::Time m_ordered_at = {};
    core::Time m_facts_at = {}; /// then the next ones are taken
    std::optional<core::Time> m_reorder_at;
    int m_holds = 0;
    bool m_is_order_outdated = false; /// while it is held
    PhotoSelection m_selection;
    std::optional<model::PhotoId> m_to_visit; /// as soon as it is listed
    std::unordered_set<std::filesystem::path::string_type> m_to_select;

    std::vector<int> m_wanted;
    uint64_t m_prepared_order = 0; /// the order whose photos the loader has got
    std::set<int> m_loading;
    std::vector<ThumbnailResult> m_failed;
    ThumbnailLoader m_loader;
    DriveThreads m_drives;
};

/// Every setting that changes the picture.
std::string describeLook(const model::RenderRequest & request);
}
