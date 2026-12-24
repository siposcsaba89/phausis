#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <core/presets.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include "app/part.h"
#include "app/settings_tasks.h"
#include "logic/texts.h"

namespace desktop
{
/// The list of presets, and the dialogs that save, rename and delete them.
class PresetTasks final : public Part
{
public:
    using Photos = SettingsTasks::Photos;

    PresetTasks(const Shared & shared, SettingsTasks & settings);

    bool openList(std::string_view name, Rml::Element & button) override;
    void showMenu(model::Point place);
private:
    struct Question;

    /// Reads the presets. The function is left out when something else was opened meanwhile.
    void read(std::function<void(const core::PresetList &)> use);
    /// A preset of the list goes to the photos, a new one comes from the current one of them.
    std::vector<MenuItem> itemsOf(const core::PresetList & list, const Photos & photos, const Photos & current);
    void askToSave(const model::PhotoId & photo);
    void manage();
    void askName(const std::string & name);
    void askToDelete(const std::string & name);
    std::function<void()> closing();
    template <typename Function>
    auto ifAlive(Function function)
    {
        return [alive = std::weak_ptr(m_alive), function = std::move(function)](auto &&... arguments) {
            if (alive.lock())
                function(std::forward<decltype(arguments)>(arguments)...);
        };
    }

    const Shared & m_shared;
    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    SettingsTasks & m_settings;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
