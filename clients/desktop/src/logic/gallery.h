#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <core/workspace.h>
#include "logic/photo_order.h"
#include "logic/thumbnail_loader.h"

namespace desktop
{
struct GalleryPhoto : ListedFile
{
    using ListedFile::ListedFile;

    std::string time_text;
    bool is_edited = false;
    int version = 1; /// of its look, grows with every edit
    bool has_no_preview = false; /// then it is rendered like an edited one
    std::shared_ptr<const EditLook> look; /// empty until the edit was loaded
};

/// The photos of a folder in the order they are shown, and their thumbnails. Photos are named by an index that stays the
/// same until another folder is opened. Belongs to the main thread, and must end before the workspace.
class Gallery
{
public:
    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(std::string)> on_problem; /// a sentence for the user
        std::function<void()> on_ready; /// from any thread: update() has something to do
    };

    Gallery(core::Workspace & workspace, ThumbnailServices services, Callbacks callbacks);
    ~Gallery();
    Gallery(const Gallery &) = delete;
    Gallery & operator=(const Gallery &) = delete;

    /// Photos in the folders inside are shown too.
    void openFolder(const std::filesystem::path & folder);
    /// Selects the photo of the editor. If it is not in the gallery, its folder is opened.
    void follow(const model::PhotoId & photo);
    void search(const std::string & text);
    void sort(const PhotoSort & sort);

    /// Null before the first folder.
    const std::optional<std::filesystem::path> & folder() const;
    bool isListing() const;
    const std::vector<GalleryPhoto> & photos() const;
    const std::vector<int> & shown() const;
    /// Another one for each opened folder.
    uint64_t listNumber() const;
    /// Grows when the shown photos or their order change.
    uint64_t orderNumber() const;
    /// Grows when the user asked for other photos, or for another order.
    uint64_t viewNumber() const;
    /// The place among the shown photos, or -1.
    int positionOf(int photo) const;
    const std::string & searchText() const;
    const PhotoSort & sorting() const;

    /// -1 without a selection. It can be a photo that the search hides.
    int selected() const;
    void select(int photo);
    /// Of the selected photo, among the shown ones. Empty at the end.
    std::optional<int> neighbour(int step) const;

    /// The photos without a thumbnail that are needed now, the most important first. All others are dropped.
    void want(std::vector<int> photos);
    /// Takes what the threads have found out.
    void update();
    /// Results for a look that is not the current one are left out.
    std::vector<ThumbnailResult> takeThumbnails(size_t limit);
    bool hasThumbnails() const;
    bool isIdle() const;
private:
    struct Scan;

    void open(const std::filesystem::path & folder, bool with_subfolders);
    void add(uint64_t list, std::vector<core::ListedPhoto> photos, std::vector<catalog::FileStamp> stamps);
    void finishListing(uint64_t list, const std::optional<model::Error> & error);
    void reorder();
    void handle(const core::Event & event);
    void refresh(const core::Document & document);
    void loadLook(int photo);
    void schedule();

    core::Workspace & m_workspace;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); /// for calls that can come after the end
    int m_subscription = 0;
    std::shared_ptr<Scan> m_scan;

    std::optional<std::filesystem::path> m_folder;
    uint64_t m_list = 0;
    bool m_listing = false;
    size_t m_unknown_times = 0;
    std::vector<GalleryPhoto> m_photos;
    std::unordered_map<std::filesystem::path::string_type, int> m_by_path;
    std::vector<int> m_shown;
    std::vector<int> m_positions;
    uint64_t m_order_number = 0;
    uint64_t m_view_number = 0;
    std::string m_search;
    PhotoSort m_sort;
    int m_selected = -1;
    std::optional<model::PhotoId> m_to_select;

    std::vector<int> m_wanted;
    std::set<int> m_loading;
    std::vector<ThumbnailResult> m_failed;
    ThumbnailLoader m_loader;
    core::WorkerThreads m_scanner{1};
};

/// Every setting that changes the picture.
std::string describeLook(const model::RenderRequest & request);
/// 23 Aug 2020, 14:05
std::string timeText(std::chrono::local_seconds time);
}
