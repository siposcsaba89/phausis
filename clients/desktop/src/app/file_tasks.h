#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <core/file_changes.h>
#include <core/photo_changes.h>
#include <core/photo_names.h>
#include <core/workspace.h>
#include "app/change_steps.h"
#include "app/dialogs.h"
#include "app/explorer.h"
#include "app/job_progress.h"
#include "app/settings_tasks.h"
#include "app/ui.h"
#include "logic/actions.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/window_content.h"

namespace desktop
{
/// Everything the user can do with files and folders: asks what is needed, starts it and tells how it ended. Belongs to
/// the main thread. It must end before all it was given.
class FileTasks
{
public:
    using Photos = std::vector<model::PhotoId>;

    struct Callbacks
    {
        std::function<void()> on_change;
        /// Asks with the dialog of the system. The function is called later, or never when the user chooses nothing.
        std::function<void(const std::filesystem::path & start, std::function<void(std::filesystem::path)>)> choose_folder;
        std::function<void(int)> open_photo;
        std::function<void()> show_gallery;
        std::function<void(const std::filesystem::path &)> show_folder;
        std::function<bool()> is_in_gallery;
        std::function<void(const Photos &)> export_photos;
        std::function<void(std::vector<core::PhotoToName>)> rename_photos; /// several
        std::function<void(SettingsAction, const Photos &)> change_settings;
        std::function<bool()> can_paste; /// settings
        std::function<void(model::Point)> show_presets;
        std::function<void(const Photos &, const core::MarkPatch &)> mark_photos;
        std::function<void()> leave_crop;
    };

    FileTasks(core::Workspace & workspace, Ui & ui, Dialogs & dialogs, JobProgress & progress, ChangeSteps & steps,
        Gallery & gallery, Explorer & explorer, Editor & editor, Callbacks callbacks);
    ~FileTasks();
    FileTasks(const FileTasks &) = delete;
    FileTasks & operator=(const FileTasks &) = delete;

    void addActions(Actions & actions);
    /// For what is there. The place is in pixels.
    void openMenu(Rml::Element * element, model::Point place);
    /// Fills in what the window shows of the files.
    void describe(WindowContent & content) const;
    /// The photo for the arrow keys of the editor. After the open photo has left the gallery, the next one is the one that
    /// took its place.
    std::optional<int> neighbour(int step) const;
    void photoOpened();

    /// The selected photos of the gallery, or the open one.
    Photos chosenPhotos() const;
    /// The current one of them, or nothing.
    Photos currentPhoto() const;
    void showInExplorer(const std::filesystem::path & path, bool is_folder);
    void askName(const model::PhotoId & photo);
    /// Of the selected photos.
    void askNames();
    void askTarget(const Photos & photos);
    void move(const Photos & photos, const std::filesystem::path & folder);
    void askToRecycle(const Photos & photos);
    void askFolderName(const std::filesystem::path & parent);
    void deleteFolder(const std::filesystem::path & folder);
    void tidyJpegs();
private:
    /// What a dialog knows between the question and the answer.
    struct Question;
    struct Target
    {
        std::filesystem::path folder; /// where the photos go
        bool is_other_drive = false;
    };

    std::optional<std::filesystem::path> chosenFolder() const;
    bool isInTree() const;
    void rename();
    void recycle();
    void makeFolder();
    void collapseFolders();
    void openMenuByKey();
    void showPhotoMenu(model::Point place);
    void showRatingMenu(const Photos & photos, model::Point place);
    void showFolderMenu(const FolderRow & row, model::Point place);
    void startMove(const Photos & photos, const std::filesystem::path & folder, bool is_other_drive);
    void showPairs(core::PairedJpegs found);
    void track(const model::Result<uint64_t> & job, Target target);
    void handle(const core::Event & event);
    void tell(Message message);
    std::function<void()> closing();
    /// Wraps a function that can be called after the end of this object.
    template <typename Function>
    auto ifAlive(Function function)
    {
        return [alive = std::weak_ptr(m_alive), function = std::move(function)](auto &&... arguments) {
            if (alive.lock())
                function(std::forward<decltype(arguments)>(arguments)...);
        };
    }

    core::Workspace & m_workspace;
    Ui & m_ui;
    Dialogs & m_dialogs;
    JobProgress & m_progress;
    ChangeSteps & m_steps;
    Gallery & m_gallery;
    Explorer & m_explorer;
    Editor & m_editor;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    int m_subscription = 0;
    std::optional<model::PhotoId> m_away; /// the open photo, when it was moved out of the gallery
};
}
