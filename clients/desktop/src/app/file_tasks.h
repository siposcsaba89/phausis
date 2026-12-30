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
#include "app/export_dialog.h"
#include "app/job_progress.h"
#include "app/mark_tasks.h"
#include <app/group_tasks.h>
#include "app/part.h"
#include "app/preset_tasks.h"
#include "app/rename_dialog.h"
#include "app/settings_tasks.h"
#include "app/ui.h"
#include "logic/actions.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/window_content.h"

namespace desktop
{
/// Everything the user can do with files and folders: asks what is needed, starts it and tells how it ended.
class FileTasks final : public Part
{
public:
    using Photos = Shared::Photos;

    /// The other parts in the menu of a photo.
    struct Others
    {
        ExportDialog & exporting;
        RenameDialog & renaming;
        SettingsTasks & settings;
        PresetTasks & presets;
        MarkTasks & marks;
        GroupTasks & groups;
    };
    struct Callbacks
    {
        std::function<void(int)> open_photo;
        std::function<void()> show_gallery;
        std::function<void(const std::filesystem::path &)> show_folder;
        std::function<void()> leave_crop;
    };

    /// What the menus of photos work on, and what they can do with it now.
    struct Chosen
    {
        Photos photos;
        Photos with_groups;
        bool has_raw = false;
        bool can_copy = false;
        bool can_paste = false;
        bool can_recycle = false;
    };

    FileTasks(const Shared & shared, Others others, Callbacks callbacks);
    ~FileTasks() override;

    void addActions(Actions & actions) override;
    /// For what is there. The place is in pixels.
    void openMenu(Rml::Element * element, model::Point place);
    void openMenuByKey();
    Chosen chosen() const;
    void describe(WindowContent & content) const override;
    /// The photo for the arrow keys of the editor. After the open photo has left the gallery, the next one is the one that
    /// took its place.
    std::optional<int> neighbour(int step) const;
    void photoOpened();

    void askName(const model::PhotoId & photo);
    /// Of the selected photos.
    void askNames();
    void askTarget(const Photos & photos);
    void move(const Photos & photos, const std::filesystem::path & folder);
    void askToRecycle(const Photos & photos);
    void askFolderName(const std::filesystem::path & parent);
    void deleteFolder(const std::filesystem::path & folder);
    /// Only when all folders of the list are known.
    bool canTidy() const;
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
    void showPhotoMenu(model::Point place);
    void showRatingMenu(const Photos & photos, model::Point place);
    void showFolderMenu(const FolderRow & row, model::Point place);
    void startMove(const Photos & photos, const std::filesystem::path & folder, bool is_other_drive);
    void showPairs(core::PairedJpegs found);
    void track(const model::Result<uint64_t> & job, Target target);
    void handle(const core::Event & event);
    void tell(Message message);
    /// Tells the user when these photos still wait for their export, which needs them where they are.
    bool areNeeded(const Photos & photos);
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

    const Shared & m_shared;
    Others m_others;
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
