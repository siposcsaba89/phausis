#pragma once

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
#include "app/change_steps.h"
#include "app/dialogs.h"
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

/// One switch for each setting that can be chosen alone. They change the set.
std::vector<DialogField> settingSwitches(const Texts & texts, std::shared_ptr<std::set<model::ParamId>> chosen,
    bool with_spots = true);

/// Copies, pastes and resets the settings of photos. Belongs to the main thread. It must end before all it was given.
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

    SettingsTasks(core::Workspace & workspace, Dialogs & dialogs, ChangeSteps & steps, Callbacks callbacks);
    SettingsTasks(const SettingsTasks &) = delete;
    SettingsTasks & operator=(const SettingsTasks &) = delete;

    void run(SettingsAction action, const Photos & photos);
    /// Gives the photos these settings. The key is of the sentence about it.
    void use(const Photos & photos, core::CopiedSettings settings, std::string_view success);
    /// Something was copied.
    bool canPaste() const;
private:
    struct Copied
    {
        std::string name; /// of the photo
        core::CopiedSettings settings; /// as they were when they were copied
    };

    void copy(const model::PhotoId & photo);
    void paste(const Photos & photos, const std::set<model::ParamId> & settings);
    void ask(const Photos & photos);
    void paste(const Photos & photos, core::CopiedSettings settings, std::string_view success);
    void change(const Photos & photos, core::PhotoChange change, std::string_view success);
    void tell(Message message);

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    ChangeSteps & m_steps;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::optional<Copied> m_copied;
};
}
