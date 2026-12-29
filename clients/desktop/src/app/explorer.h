#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>
#include <common/settings_store.h>
#include <core/workspace.h>
#include "app/folder_view.h"
#include "app/gallery_view.h"
#include "logic/actions.h"
#include "logic/drive_threads.h"
#include "logic/folder_tree.h"
#include "logic/gallery.h"
#include "system/folders.h"

namespace desktop
{
/// The folder panel, and everything that is remembered of the gallery. Belongs to the main thread. It must end before the
/// workspace and the elements.
class Explorer
{
public:
    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void()> on_folders; /// the tree has changed, perhaps while it is not visible
        std::function<void(const std::filesystem::path &)> show; /// the user wants to see a folder
        std::function<void(Message)> tell;
    };

    Explorer(core::Workspace & workspace, common::SettingsStore & store, const Texts & texts, Callbacks callbacks);
    ~Explorer();
    Explorer(const Explorer &) = delete;
    Explorer & operator=(const Explorer &) = delete;

    const common::GallerySettings & settings() const;
    /// At 100 %. 0 for the one of the layout.
    void setFilmstripHeight(bool is_upright, float height);
    /// For fingers the folders and the info lie over the photos, closed at first, and the next photo comes after a mark.
    void useTouch(bool is_for_touch);
    bool isShown() const { return m_is_for_touch ? m_is_drawer_open : m_settings.folders_shown; }
    bool isInfoShown() const { return m_is_for_touch ? m_is_info_open : m_settings.info_shown; }
    bool goesOnAfterMark() const { return m_is_for_touch ? m_settings.touch_next_after_mark : m_settings.next_after_mark; }
    /// Whether the settings want the photos in the subfolders of this one too. Never those of a whole drive.
    bool includesSubfolders(const std::filesystem::path & folder) const;
    WatchFolder watch() const;
    /// Gives them their settings. They must live as long.
    void attach(Gallery & gallery, GalleryView & grid, Rml::ElementDocument & document);
    /// To the elements of another document, before the old one is gone. The panel keeps its scroll position.
    void moveTo(Rml::ElementDocument & document);

    void toggle();
    void toggleSubfolders();
    void openParent();
    void toggleInfo();
    void toggleFilmstrip();
    void toggleNextAfterMark();
    /// Drives can come and go, and nobody tells.
    void refreshDrives();
    void addActions(Actions & actions);
    /// These three do nothing and return false when the keyboard does not belong to the panel.
    bool move(GridMove direction);
    bool openRow();
    bool leave();

    /// Takes over what has changed in the gallery.
    void update();
    /// When update() must be called without another reason.
    std::optional<core::Time> nextDeadline() const;
    void prepare();
    /// After an update of the elements while the gallery is visible. True when they have to be updated again.
    bool sync();
    /// Writes the settings now if they have changed.
    void save();

    /// Moves the cursor to a folder that has just been made.
    void goTo(const std::filesystem::path & folder);
    /// It has just been deleted.
    void forget(const std::filesystem::path & folder);

    FolderTree & tree();
    FolderView & view();
private:
    struct Drive : system::Drive
    {
        std::optional<bool> is_ready;
    };
    struct Rows;

    void createView(Rml::ElementDocument & document);
    bool hasKeyboard() const;
    bool isDriveShown() const;
    bool canOpenParent() const;
    void show(int row);
    void load(const std::filesystem::path & folder);
    void look(std::vector<std::filesystem::path> folders);
    void takeDrives(const std::vector<system::Drive> & drives);
    void takeLabel(const std::filesystem::path & path, const std::optional<std::string> & label);
    void showDrives();
    void takeChanges(const FolderChanges & changes);
    void noteFolder();

    core::Workspace & m_workspace;
    const Texts & m_texts;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::function<void(std::function<void()>)> m_post; /// for other threads
    common::SettingsStore & m_store;
    common::GallerySettings m_settings;
    common::GallerySettings m_noted; /// as they are saved now or at the time below
    std::optional<core::Time> m_save_at;

    Gallery * m_gallery = nullptr;
    GalleryView * m_grid = nullptr;
    std::unique_ptr<FolderView> m_view;
    FolderTree m_tree;
    std::vector<Drive> m_drives;
    std::vector<FolderPlace> m_places;
    std::filesystem::path m_folder; /// of the gallery
    uint64_t m_list = 0;
    bool m_is_noted = true; /// the shown folder is one of the last folders
    bool m_by_shortcut = false;
    bool m_is_for_touch = false;
    bool m_is_drawer_open = false;
    bool m_is_info_open = false;

    system::FolderWatcher m_watcher;
    std::map<std::filesystem::path, std::shared_ptr<void>> m_watches; /// one for each drive, or for each open folder
    std::shared_ptr<Rows> m_rows;
    uint64_t m_rows_number = 0;
    DriveThreads m_threads;
};
}
