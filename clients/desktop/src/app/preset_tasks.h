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
#include "app/settings_tasks.h"
#include "logic/texts.h"

namespace desktop
{
/// The list of presets, and the dialogs that save, rename and delete them. Belongs to the main thread. It must end before
/// all it was given.
class PresetTasks
{
public:
    using Photos = SettingsTasks::Photos;

    struct Callbacks
    {
        std::function<void()> on_change;
        std::function<void(Message)> tell;
    };

    PresetTasks(core::Workspace & workspace, Dialogs & dialogs, SettingsTasks & settings, const Texts & texts, Callbacks callbacks);
    PresetTasks(const PresetTasks &) = delete;
    PresetTasks & operator=(const PresetTasks &) = delete;

    /// A preset of the list goes to the photos, a new one comes from the current one of them.
    void showList(Rml::Element & button, const Photos & photos, const Photos & current);
    void showMenu(model::Point place, const Photos & photos, const Photos & current);
private:
    struct Question;

    /// Reads the presets. The function is left out when something else was opened meanwhile.
    void read(std::function<void(const core::PresetList &)> use);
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

    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    SettingsTasks & m_settings;
    const Texts & m_texts;
    Callbacks m_callbacks;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
