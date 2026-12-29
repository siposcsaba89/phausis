#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <common/problem_report.h>
#include "app/dialogs.h"
#include "app/part.h"
#include "logic/texts.h"

namespace desktop
{
/// Makes the file with a problem report and offers one after a crash.
class ReportTasks final : public Part
{
public:
    /// Another folder than the desktop. Explorer does not show it.
    ReportTasks(const Shared & shared, std::optional<std::filesystem::path> folder);

    void addActions(Actions & actions) override;
    void ask();
    void offerAfterCrash();
    void openPage() const;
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

    const Shared & m_shared;
    Dialogs & m_dialogs;
    std::optional<std::filesystem::path> m_folder;
    State m_state;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
