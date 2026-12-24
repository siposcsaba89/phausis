#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <common/settings.h>
#include <core/jobs.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include "app/job_progress.h"
#include "logic/dialog_content.h"

namespace desktop
{
/// Asks how photos are exported, starts it, and shows the progress and the result. Belongs to the main thread. It must end
/// before all it was given.
class ExportDialog
{
public:
    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(Message)> tell;
        /// Asks with the dialog of the system. The function is called later, or never when the user chooses nothing.
        std::function<void(const std::filesystem::path & start, std::function<void(std::filesystem::path)>)> choose_folder;
        std::function<void(const std::filesystem::path &)> show_file;
        std::function<void(const common::ExportSettings &)> save;
    };

    ExportDialog(core::Workspace & workspace, Dialogs & dialogs, JobProgress & progress, common::ExportSettings settings,
        Callbacks callbacks);
    ExportDialog(const ExportDialog &) = delete;
    ExportDialog & operator=(const ExportDialog &) = delete;

    void ask(std::vector<model::PhotoId> photos);
    /// As if the user had chosen it in the dialog of the system.
    void useFolder(const std::filesystem::path & folder);
private:
    /// What the open dialog shows.
    struct Question
    {
        std::vector<model::PhotoId> photos;
        size_t left_out = 0; /// JPEGs
        std::optional<std::string> other_size; /// the text, when none of the sizes in the list is chosen
        bool replaces = false;
        bool is_answered = false;
        Message problem;
    };

    std::filesystem::path target() const;
    DialogContent describe(const Texts & texts);
    std::vector<MenuItem> folders(const Texts & texts);
    std::vector<MenuItem> sizes(const Texts & texts);
    std::vector<MenuItem> formats(const Texts & texts);
    std::vector<MenuItem> waysToReplace(const Texts & texts);
    void answer();
    void start(const std::filesystem::path & folder);
    void refuse(Message problem);
    void finish(const core::Job & job);

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    JobProgress & m_progress;
    common::ExportSettings m_settings;
    Callbacks m_callbacks;
    Question m_question;
    std::filesystem::path m_folder; /// of the running job
    bool m_is_running = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
