#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <common/settings.h>
#include <core/jobs.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include <app/ended_job.h>
#include "app/job_progress.h"
#include "app/part.h"
#include "logic/dialog_content.h"

namespace desktop
{
/// Asks how photos are exported, starts it, and shows the progress and the result.
class ExportDialog final : public Part
{
public:
    explicit ExportDialog(const Shared & shared);

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    void handle(const SDL_Event & event) override { m_notice.handle(event); }
    void update() override;
    std::optional<core::Time> nextDeadline() const override { return m_notice.nextDeadline(); }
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
        bool shares = false; /// afterwards
        Message problem;
    };

    std::filesystem::path target() const;
    DialogContent describe(const Texts & texts);
    std::vector<MenuItem> folders(const Texts & texts);
    std::vector<MenuItem> sizes(const Texts & texts);
    std::vector<MenuItem> formats(const Texts & texts);
    /// The chosen ones, if the file type can have them.
    color::OutputSpace colours() const;
    std::vector<MenuItem> spaces(const Texts & texts);
    std::vector<MenuItem> waysToReplace(const Texts & texts);
    void answer(bool shares = false);
    void start(const std::filesystem::path & folder);
    void refuse(Message problem);
    void finish(const core::Job & job);
    void showEnded();
    /// It has ended with something the user should still see: a photo is missing, or the files wait to be shared.
    bool hasNews() const;
    void showResult(const core::Job & job);
    void dismissNotice();
    void share(const std::vector<std::filesystem::path> & files);

    const Shared & m_shared;
    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    JobProgress & m_progress;
    common::ExportSettings m_settings;
    Question m_question;
    std::filesystem::path m_folder; /// of the running job
    bool m_is_running = false;
    core::Time m_started = {};
    std::optional<uint64_t> m_hidden; /// the export that goes on without a dialog
    std::optional<core::Job> m_ended; /// it has ended, and its result was not looked at yet
    EndedNotice m_notice;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
