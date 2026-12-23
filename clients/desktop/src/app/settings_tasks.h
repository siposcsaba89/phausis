#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <core/commands.h>
#include <core/photo_changes.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include "app/job_progress.h"
#include "logic/texts.h"

namespace desktop
{
enum class SettingsAction
{
    Copy, /// of the first photo
    Paste, /// all but the crop tool's
    Choose, /// asks which ones to paste
    Reset
};

/// Copies, pastes and resets the settings of photos. What was done from the gallery can be taken back for all of its photos
/// together. Belongs to the main thread. It must end before all it was given.
class SettingsTasks
{
public:
    using Photos = std::vector<model::PhotoId>;

    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(Message)> tell;
        std::function<bool()> is_in_gallery;
    };

    SettingsTasks(core::Workspace & workspace, Dialogs & dialogs, JobProgress & progress, Callbacks callbacks);
    SettingsTasks(const SettingsTasks &) = delete;
    SettingsTasks & operator=(const SettingsTasks &) = delete;

    void run(SettingsAction action, const Photos & photos);
    void undo();
    void redo();
    /// Something was copied.
    bool canPaste() const;
    bool isIdle() const;
private:
    struct Copied
    {
        std::string name; /// of the photo
        core::CopiedSettings settings; /// as they were when they were copied
    };

    /// The next step waits until endStep() is called.
    void addStep(std::function<void()> step);
    void runNext();
    void endStep();
    void copy(const model::PhotoId & photo);
    void paste(const Photos & photos, const std::set<model::ParamId> & settings);
    void ask(const Photos & photos);
    void change(const Photos & photos, core::PhotoChange change, std::string_view success);
    void step(bool back);
    void tell(Message message);

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    JobProgress & m_progress;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::optional<Copied> m_copied;
    std::deque<std::function<void()>> m_steps;
    bool m_is_busy = false;
    std::vector<core::GroupId> m_groups; /// the changes made from the gallery
    size_t m_done = 0; /// so many of them are not taken back
};
}
