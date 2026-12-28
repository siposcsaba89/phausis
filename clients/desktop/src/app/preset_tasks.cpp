#include "app/preset_tasks.h"

#include <algorithm>
#include <memory>
#include <set>
#include <utility>
#include "app/element_pointer.h"
#include "logic/messages.h"
#include "logic/photo_listing.h"
#include <model/append.h>

namespace desktop
{
struct PresetTasks::Question
{
    std::string name;
    std::set<model::ParamId> settings;
    Message problem;
    bool is_taken = false; /// there is a preset with this name
    bool is_answered = false;
};

PresetTasks::PresetTasks(const Shared & shared, SettingsTasks & settings) :
    m_shared(shared), m_workspace(shared.workspace), m_dialogs(shared.dialogs), m_settings(settings)
{
}

std::function<void()> PresetTasks::closing()
{
    return [this] { m_dialogs.close(); };
}

void PresetTasks::read(std::function<void(const core::PresetList &)> use)
{
    core::listPresets(m_workspace, m_alive.guard([this, use = std::move(use), number = m_dialogs.number()](
        const model::Result<core::PresetList> & list) {
        if (!list)
            m_shared.tell(presetsUnreadable(list.error()));
        else if (m_dialogs.number() == number && !m_dialogs.isOpen())
        {
            if (!list->unreadable.empty())
                m_shared.tell(presetsLeftOut(list->unreadable));
            use(*list);
        }
        m_shared.redraw();
    }));
}

bool PresetTasks::openList(std::string_view name, Rml::Element & button)
{
    if (name != "presets")
        return false;
    if (m_shared.finish_edits())
        read([this, button = ElementPointer(button), photos = m_shared.chosenWithGroups(), current = m_shared.currentPhoto()](
            const core::PresetList & list) {
            if (button.get())
                m_dialogs.showList(*button.get(), itemsOf(list, photos, current));
        });
    return true;
}

void PresetTasks::showMenu(model::Point place)
{
    if (m_shared.finish_edits())
        read([this, place, photos = m_shared.chosenWithGroups(), current = m_shared.currentPhoto()](const core::PresetList & list) {
            m_dialogs.showMenu(itemsOf(list, photos, current), place);
        });
}

std::vector<MenuItem> PresetTasks::itemsOf(const core::PresetList & list, const Photos & photos, const Photos & current)
{
    std::vector<MenuItem> items;
    for (const core::CopiedSettings & preset : list.presets)
        items.push_back({.label = preset.preset,
            .action = [this, photos, preset] { m_settings.use(photos, preset, "preset.applied"); },
            .is_enabled = !withoutJpegs(photos).empty()});
    if (list.presets.empty())
        items.push_back({.label = m_shared.texts("preset.none"), .action = [] {}, .is_enabled = false});
    items.push_back({.label = m_shared.texts("preset.save"), .action = [this, current] { askToSave(current.front()); },
        .starts_group = true, .is_enabled = !withoutJpegs(current).empty()});
    if (!list.presets.empty())
        items.push_back({.label = m_shared.texts("preset.manage"), .action = [this] { manage(); }});
    return items;
}

void PresetTasks::askToSave(const model::PhotoId & photo)
{
    const auto question = std::make_shared<Question>();
    question->settings = core::usualPresetSettings();
    const auto save = [this, question, photo] {
        if (std::exchange(question->is_answered, true))
            return;
        question->problem = nullptr;
        core::savePreset(m_workspace, photo, question->name, question->settings, question->is_taken, m_alive.guard(
            [this, question, number = m_dialogs.number()](const model::Result<void> & saved) {
                question->is_answered = false;
                const bool is_open = m_dialogs.number() == number;
                question->is_taken = !saved && saved.error().code == model::ErrorCode::AlreadyExists;
                if (saved && is_open)
                    m_dialogs.close();
                if (saved)
                    m_shared.tell(presetSaved(question->name));
                else if (is_open)
                    question->problem = whyNoPreset(saved.error());
                else
                    m_shared.tell(whyNoPreset(saved.error()));
                m_shared.redraw();
            }));
        m_shared.redraw();
    };
    m_dialogs.show([this, question, save, photo](const Texts & texts) {
        DialogContent content{.title = texts("preset.save_title"),
            .lines = {texts("preset.from", {{"name", fileName(photo)}})},
            .fields = {{.label = texts("preset.name"), .text = question->name,
                .enter = [question](const std::string & text) {
                    if (text == question->name)
                        return;
                    question->name = text;
                    question->is_taken = false;
                    question->problem = nullptr;
                },
                .is_long = true}},
            .problem = question->problem ? question->problem(texts) : std::string(),
            .buttons = {{.label = texts(question->is_taken ? "button.replace" : "button.save"), .action = save, .is_default = true,
                            .is_enabled = !question->is_answered && !question->name.empty() && !question->settings.empty()},
                {.label = texts("button.cancel"), .action = closing()}},
            .cancel = closing()};
        model::append(content.fields, settingSwitches(texts,
            std::shared_ptr<std::set<model::ParamId>>(question, &question->settings), false));
        return content;
    });
    m_shared.redraw();
}

void PresetTasks::manage()
{
    read([this](const core::PresetList & list) {
        if (list.presets.empty() && list.unreadable.empty())
            return;
        std::vector<std::pair<std::string, bool>> names;
        for (const core::CopiedSettings & preset : list.presets)
            names.push_back({preset.preset, true});
        for (const core::UnreadablePreset & preset : list.unreadable)
            names.push_back({preset.name, false});
        m_dialogs.show([this, names](const Texts & texts) {
            DialogContent content{.title = texts("preset.manage_title"),
                .buttons = {{.label = texts("button.close"), .action = closing(), .is_default = true}},
                .cancel = closing()};
            for (const auto & [name, is_readable] : names)
                content.fields.push_back({.label = name, .note = is_readable ? std::string() : texts("preset.unreadable"),
                    .choice = texts("preset.change"), .list = [this, name] {
                    return std::vector<MenuItem>{
                        {.label = m_shared.texts("menu.rename"), .action = [this, name] { askName(name); }},
                        {.label = m_shared.texts("preset.delete"), .action = [this, name] { askToDelete(name); }}};
                }});
            return content;
        });
    });
}

void PresetTasks::askName(const std::string & name)
{
    const auto question = std::make_shared<Question>();
    const auto rename = [this, question, name] {
        if (std::exchange(question->is_answered, true))
            return;
        question->problem = nullptr;
        core::renamePreset(m_workspace, name, m_dialogs.input(), m_alive.guard([this, question, number = m_dialogs.number()](
            const model::Result<void> & renamed) {
            question->is_answered = false;
            const bool is_open = m_dialogs.number() == number;
            if (renamed && is_open)
            {
                m_dialogs.close();
                manage();
            }
            else if (!renamed && is_open)
                question->problem = whyNoPreset(renamed.error());
            else if (!renamed)
                m_shared.tell(whyNoPreset(renamed.error()));
            m_shared.redraw();
        }));
        m_shared.redraw();
    };
    const auto cancel = [this] {
        m_dialogs.close();
        manage();
    };
    m_dialogs.show([question, rename, cancel](const Texts & texts) {
        return DialogContent{.title = texts("preset.rename_title"),
            .problem = question->problem ? question->problem(texts) : std::string(),
            .buttons = {{.label = texts("button.rename"), .action = rename, .is_default = true,
                            .is_enabled = !question->is_answered},
                {.label = texts("button.cancel"), .action = cancel}},
            .cancel = cancel};
    }, name);
    m_shared.redraw();
}

void PresetTasks::askToDelete(const std::string & name)
{
    const auto cancel = [this] {
        m_dialogs.close();
        manage();
    };
    const auto remove = [this, name] {
        m_dialogs.close();
        core::deletePreset(m_workspace, name, m_alive.guard([this](const model::Result<void> & deleted) {
            if (!deleted)
                m_shared.tell(whyNoPreset(deleted.error()));
            manage();
            m_shared.redraw();
        }));
    };
    m_dialogs.show([name, remove, cancel](const Texts & texts) {
        return DialogContent{.title = texts("preset.delete_title", {{"name", name}}),
            .lines = {texts("preset.delete_note")},
            .buttons = {{.label = texts("button.delete"), .action = remove},
                {.label = texts("button.cancel"), .action = cancel, .is_default = true}},
            .cancel = cancel};
    });
    m_shared.redraw();
}
}
