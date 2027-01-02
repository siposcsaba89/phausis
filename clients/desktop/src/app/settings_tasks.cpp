#include "app/settings_tasks.h"

#include <algorithm>
#include <utility>
#include "logic/controls.h"
#include "logic/messages.h"
#include "logic/photo_listing.h"

namespace desktop
{
namespace
{
std::set<model::ParamId> allSettings()
{
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
        all.insert(info.id);
    return all;
}

bool belongsToOnePhoto(model::ParamId id)
{
    return id == model::ParamId::crop || id == model::ParamId::angle || id == model::ParamId::turn || id == model::ParamId::spots ||
        id == model::ParamId::local_adjustments;
}

std::set<model::ParamId> usualSettings()
{
    std::set<model::ParamId> settings = allSettings();
    std::erase_if(settings, belongsToOnePhoto);
    return settings;
}

/// The core always copies the whole white balance and the whole noise reduction.
std::vector<model::ParamId> partsOf(model::ParamId id)
{
    if (id == model::ParamId::white_balance_mode)
        return {model::ParamId::temperature, model::ParamId::tint};
    if (id == model::ParamId::noise_reduction)
        return {model::ParamId::brightness_noise, model::ParamId::colour_noise};
    return {};
}

bool isPartOfOther(model::ParamId id)
{
    return std::ranges::contains(partsOf(model::ParamId::white_balance_mode), id) ||
        std::ranges::contains(partsOf(model::ParamId::noise_reduction), id);
}
}

std::vector<DialogField> settingSwitches(const Texts & texts, std::shared_ptr<std::set<model::ParamId>> chosen, bool with_spots)
{
    std::vector<DialogField> fields;
    for (const model::ParamId id : settingsInOrder())
        if (!isPartOfOther(id) && (with_spots || (id != model::ParamId::spots && id != model::ParamId::local_adjustments)))
            fields.push_back({.label = settingLabel(texts, *core::findParam(id)), .is_on = chosen->contains(id),
                .toggle = [chosen, id](bool is_on) {
                    const auto set = [&](model::ParamId setting) {
                        is_on ? void(chosen->insert(setting)) : void(chosen->erase(setting));
                    };
                    set(id);
                    std::ranges::for_each(partsOf(id), set);
                }});
    return fields;
}

SettingsTasks::SettingsTasks(const Shared & shared) :
    m_shared(shared),
    m_workspace(shared.workspace),
    m_dialogs(shared.dialogs),
    m_steps(shared.steps)
{
}

void SettingsTasks::addActions(Actions & actions)
{
    actions.add("copy_settings", {[this] { run(SettingsAction::Copy, m_shared.currentPhoto()); }});
    actions.add("paste_settings", {.run = [this] { run(SettingsAction::Paste, m_shared.chosenWithGroups()); },
        .is_enabled = [this] { return canPaste(); }});
    actions.add("choose_settings", {[this] { run(SettingsAction::Choose, m_shared.chosenWithGroups()); }});
}

bool SettingsTasks::canPaste() const
{
    return m_copied.has_value();
}

void SettingsTasks::tell(Message message)
{
    if (message)
        m_shared.tell(std::move(message));
}

void SettingsTasks::run(SettingsAction action, const Photos & photos)
{
    if (!m_shared.finish_edits() || photos.empty())
        return;
    switch (action)
    {
    case SettingsAction::Copy: m_steps.add([this, photo = photos.front()] { copy(photo); }); break;
    case SettingsAction::Paste: m_steps.add([this, photos] { paste(photos, usualSettings()); }); break;
    case SettingsAction::Choose:
        m_steps.add([this, photos] {
            ask(photos);
            m_steps.end();
        });
        break;
    case SettingsAction::Reset:
        m_steps.add([this, photos] {
            change(photos, [](core::Workspace & workspace, model::PhotoId photo, core::Origin origin, core::CommandDone done) {
                core::reset(workspace, std::move(photo), allSettings(), origin, std::move(done));
            }, "settings.were_reset");
        });
        break;
    }
}

void SettingsTasks::copy(const model::PhotoId & photo)
{
    const auto copied = std::make_shared<Copied>(fileName(photo));
    m_workspace.submit({photo}, [copied](core::Command & command) {
        auto settings = core::takeSettings(command.document(), allSettings());
        if (!settings)
            return command.finish(std::unexpected(settings.error()));
        copied->settings = std::move(*settings);
        command.finish(core::CommandResult{false, command.document().revision()});
    }, [this, copied, alive = std::weak_ptr(m_alive)](const model::Result<core::CommandResult> & result) {
        if (!alive.lock())
            return;
        if (result)
        {
            m_copied = *copied;
            tell(settingsCopied(copied->name));
        }
        else
            tell(couldNotCopy(copied->name, result.error()));
        m_steps.end();
    });
}

void SettingsTasks::paste(const Photos & photos, const std::set<model::ParamId> & settings)
{
    if (!m_copied)
    {
        tell(simple("settings.nothing_copied"));
        return m_steps.end();
    }
    core::CopiedSettings copied = m_copied->settings;
    copied.settings = settings;
    paste(photos, std::move(copied), "settings.pasted");
}

void SettingsTasks::use(const Photos & photos, core::CopiedSettings settings, std::string_view success)
{
    m_steps.add([this, photos, settings = std::move(settings), success] { paste(photos, settings, success); });
}

void SettingsTasks::paste(const Photos & photos, core::CopiedSettings settings, std::string_view success)
{
    change(photos, [settings = std::move(settings)](core::Workspace & workspace, model::PhotoId photo, core::Origin origin,
        core::CommandDone done) { core::pasteSettings(workspace, std::move(photo), settings, origin, std::move(done)); }, success);
}

void SettingsTasks::ask(const Photos & photos)
{
    if (!m_copied)
        return tell(simple("settings.nothing_copied"));
    const size_t raws = withoutJpegs(photos).size();
    if (raws == 0)
        return tell(simple("notice.jpeg_only_shown"));
    const auto chosen = std::make_shared<std::set<model::ParamId>>(usualSettings());
    const auto close = [this] { m_dialogs.close(); };
    const auto answer = [this, photos, chosen] {
        m_dialogs.close();
        m_steps.add([this, photos, chosen] { paste(photos, *chosen); });
    };
    m_dialogs.show([count = raws, name = m_copied->name, chosen, close, answer](const Texts & texts) {
        DialogContent content{.title = texts.counted("paste.title", count),
            .lines = {texts("paste.from", {{"name", name}})},
            .buttons = {{.label = texts("button.paste"), .action = answer, .is_default = true, .is_enabled = !chosen->empty()},
                {.label = texts("button.cancel"), .action = close}},
            .cancel = close};
        content.fields = settingSwitches(texts, chosen);
        return content;
    });
    m_shared.redraw();
}

void SettingsTasks::change(const Photos & photos, core::PhotoChange change, std::string_view success)
{
    const bool in_gallery = m_shared.is_in_gallery();
    const uint64_t number = core::startChange(m_workspace, photos, core::Actor::User, std::move(change));
    m_steps.follow(number, [this, success, in_gallery](const core::Job & job) {
        const bool changed = std::ranges::any_of(job.items, [](const core::JobItem & item) {
            return item.result && *item.result && (*item.result)->changed;
        });
        if (in_gallery && changed)
            m_steps.remember(job.group, [](const core::Job & step, bool back) {
                return describeChange(step, back ? "settings.undone" : "settings.redone");
            });
        return describeChange(job, in_gallery ? success : std::string_view());
    });
}
}
