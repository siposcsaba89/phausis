#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <core/jobs.h>
#include <core/workspace.h>
#include "app/dialogs.h"

namespace desktop
{
struct ProgressOptions
{
    bool has_dialog = true;
    std::chrono::milliseconds pause{0}; /// before the dialog appears
    std::string_view hint = {}; /// the key of a sentence above the progress
    /// When there is one, the user can close the dialog while the job goes on. It is called then.
    std::function<void()> on_hide = {};
    std::function<void(const core::Job &)> on_progress = {};
    /// More lines for the dialog.
    std::function<std::vector<std::string>(const Texts &)> details = {};
};

/// Shows a dialog while a job runs, with a button to stop it, and tells when it has ended. Belongs to the main thread. It
/// must end before all it was given.
class JobProgress
{
public:
    JobProgress(core::Workspace & workspace, Dialogs & dialogs, std::function<void()> on_change);
    ~JobProgress();
    JobProgress(const JobProgress &) = delete;
    JobProgress & operator=(const JobProgress &) = delete;

    /// The function is called once, at once when the job has already ended. The dialog is closed then.
    void follow(uint64_t job, std::function<void(const core::Job &)> ended, ProgressOptions options = {});
    /// Shows the dialog again after the user has closed it.
    void showAgain(uint64_t job);
    void update();
    /// When update() must be called without another reason.
    std::optional<core::Time> nextDeadline() const;
private:
    struct Running
    {
        std::function<void(const core::Job &)> ended;
        std::string_view hint = {};
        std::function<void()> on_hide = {};
        std::function<void(const core::Job &)> on_progress = {};
        std::function<std::vector<std::string>(const Texts &)> details = {};
        std::optional<core::Time> show_at = {};
        uint64_t dialog = 0; /// or 0
    };

    void show(uint64_t job, Running & running);
    void handle(const core::Event & event);

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    std::function<void()> m_on_change;
    int m_subscription = 0;
    std::map<uint64_t, Running> m_running; /// by the number of the job
};
}
