#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <common/problem_report.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include "logic/texts.h"

namespace desktop
{
/// Makes the file with a problem report and offers one after a crash. Belongs to the main thread.
class ReportTasks
{
public:
    struct Options
    {
        std::filesystem::path settings_file;
        std::filesystem::path folder; /// where the reports go
        std::function<void()> on_change;
        std::function<void(const std::filesystem::path &)> show_file;
        std::function<std::optional<model::PhotoId>()> photo; /// the one that is open or chosen
    };

    ReportTasks(core::Workspace & workspace, Dialogs & dialogs, Options options);

    void ask();
    void offerAfterCrash();
private:
    enum class Step
    {
        Question,
        Writing,
        Done
    };
    struct State
    {
        Step step = Step::Question;
        common::ReportFiles files;
        std::optional<model::PhotoId> photo;
        bool with_photo = false;
        bool has_failed = false;
        std::filesystem::path report;
    };

    DialogContent describe(const Texts & texts);
    DialogContent describeDone(const Texts & texts) const;
    void write();
    void finish(const model::Result<std::filesystem::path> & report);

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    Options m_options;
    State m_state;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
