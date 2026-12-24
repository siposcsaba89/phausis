#pragma once

#include <atomic>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <common/settings.h>
#include <core/photo_names.h>
#include <core/workspace.h>
#include "app/change_steps.h"
#include "app/dialogs.h"
#include "app/part.h"
#include "logic/dialog_content.h"

namespace desktop
{
/// Asks for the pattern of the new names of several photos, shows all of them, and renames the photos.
class RenameDialog final : public Part
{
public:
    explicit RenameDialog(const Shared & shared);
    ~RenameDialog() override;

    /// A new counter follows the order of the photos.
    void ask(std::vector<core::PhotoToName> photos);
private:
    struct Problem
    {
        size_t count = 0;
        std::vector<model::PhotoId> first; /// some of them
    };

    /// What the open dialog shows.
    struct Question
    {
        std::vector<core::PhotoToName> photos;
        std::string place;
        std::string first_number = "1";
        std::optional<core::NameFacts> facts; /// empty while they are read
        size_t read = 0;
        std::vector<core::PlannedName> plan;
        size_t new_names = 0;
        Problem numbered; /// the new names that are taken
        std::map<core::NameProblem, Problem> problems;
        Message wrong_pattern;
    };

    void read();
    void stopReading();
    void plan();
    void setNumber(core::NumberPart number);
    DialogContent describe(const Texts & texts);
    DialogList names(const Texts & texts) const;
    std::string problems(const Texts & texts) const;
    void start();

    const Shared & m_shared;
    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    ChangeSteps & m_steps;
    common::RenameSettings m_settings;
    Question m_question;
    std::shared_ptr<std::atomic<bool>> m_stop; /// of the reading
};
}
