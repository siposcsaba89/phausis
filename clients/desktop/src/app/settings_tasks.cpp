#include "app/settings_tasks.h"

#include <algorithm>
#include <utility>
#include "logic/messages.h"

namespace desktop
{
namespace
{
/// Most changes end before, and then no dialog flashes up.
constexpr ProgressOptions PROGRESS{.pause = std::chrono::milliseconds(300)};

std::set<model::ParamId> allSettings()
{
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
        all.insert(info.id);
    return all;
}

bool isFraming(model::ParamId id)
{
    return id == model::ParamId::crop || id == model::ParamId::angle || id == model::ParamId::turn;
}

std::set<model::ParamId> usualSettings()
{
    std::set<model::ParamId> settings = allSettings();
    std::erase_if(settings, isFraming);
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

SettingsTasks::SettingsTasks(core::Workspace & workspace, Dialogs & dialogs, JobProgress & progress, Callbacks callbacks) :
    m_workspace(workspace),
    m_dialogs(dialogs),
    m_progress(progress),
    m_callbacks(std::move(callbacks))
{
}

bool SettingsTasks::canPaste() const
{
    return m_copied.has_value();
}

bool SettingsTasks::isIdle() const
{
    return !m_is_busy;
}

void SettingsTasks::addStep(std::function<void()> step)
{
    m_steps.push_back(std::move(step));
    runNext();
}

void SettingsTasks::runNext()
{
    if (m_is_busy || m_steps.empty())
        return;
    m_is_busy = true;
    const std::function<void()> next = std::move(m_steps.front());
    m_steps.pop_front();
    next();
}

void SettingsTasks::endStep()
{
    m_is_busy = false;
    m_callbacks.on_change();
    runNext();
}

void SettingsTasks::tell(Message message)
{
    if (message)
        m_callbacks.tell(std::move(message));
}

void SettingsTasks::run(SettingsAction action, const Photos & photos)
{
    if (photos.empty())
        return;
    switch (action)
    {
    case SettingsAction::Copy: addStep([this, photo = photos.front()] { copy(photo); }); break;
    case SettingsAction::Paste: addStep([this, photos] { paste(photos, usualSettings()); }); break;
    case SettingsAction::Choose:
        addStep([this, photos] {
            ask(photos);
            endStep();
        });
        break;
    case SettingsAction::Reset:
        addStep([this, photos] {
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
        copied->settings = core::takeSettings(command.document(), allSettings());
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
        endStep();
    });
}

void SettingsTasks::paste(const Photos & photos, const std::set<model::ParamId> & settings)
{
    if (!m_copied)
    {
        tell(simple("settings.nothing_copied"));
        return endStep();
    }
    core::CopiedSettings copied = m_copied->settings;
    copied.settings = settings;
    change(photos, [copied](core::Workspace & workspace, model::PhotoId photo, core::Origin origin, core::CommandDone done) {
        core::pasteSettings(workspace, std::move(photo), copied, origin, std::move(done));
    }, "settings.pasted");
}

void SettingsTasks::ask(const Photos & photos)
{
    if (!m_copied)
        return tell(simple("settings.nothing_copied"));
    const auto chosen = std::make_shared<std::set<model::ParamId>>(usualSettings());
    const auto close = [this] { m_dialogs.close(); };
    const auto answer = [this, photos, chosen] {
        m_dialogs.close();
        addStep([this, photos, chosen] { paste(photos, *chosen); });
    };
    m_dialogs.show([count = photos.size(), name = m_copied->name, chosen, close, answer](const Texts & texts) {
        DialogContent content{.title = texts.counted("paste.title", count),
            .lines = {texts("paste.from", {{"name", name}})},
            .buttons = {{.label = texts("button.paste"), .action = answer, .is_default = true, .is_enabled = !chosen->empty()},
                {.label = texts("button.cancel"), .action = close}},
            .cancel = close};
        for (const core::ParamInfo & info : core::paramList())
            if (!isPartOfOther(info.id))
                content.fields.push_back({.label = settingLabel(texts, info), .is_on = chosen->contains(info.id),
                    .toggle = [chosen, id = info.id](bool is_on) {
                        const auto set = [&](model::ParamId setting) {
                            is_on ? void(chosen->insert(setting)) : void(chosen->erase(setting));
                        };
                        set(id);
                        std::ranges::for_each(partsOf(id), set);
                    }});
        return content;
    });
    m_callbacks.on_change();
}

void SettingsTasks::change(const Photos & photos, core::PhotoChange change, std::string_view success)
{
    const bool in_gallery = m_callbacks.is_in_gallery();
    const uint64_t number = core::startChange(m_workspace, photos, core::Actor::User, std::move(change));
    m_progress.follow(number, [this, success, in_gallery](const core::Job & job) {
        const bool changed = std::ranges::any_of(job.items, [](const core::JobItem & item) {
            return item.result && *item.result && (*item.result)->changed;
        });
        if (in_gallery && changed)
        {
            m_groups.resize(m_done);
            m_groups.push_back(job.group);
            ++m_done;
        }
        tell(describeChange(job, in_gallery ? success : std::string_view()));
        endStep();
    }, PROGRESS);
}

void SettingsTasks::undo()
{
    addStep([this] { step(true); });
}

void SettingsTasks::redo()
{
    addStep([this] { step(false); });
}

void SettingsTasks::step(bool back)
{
    if (back ? m_done == 0 : m_done == m_groups.size())
        return endStep();
    const core::GroupId group = m_groups[back ? --m_done : m_done++];
    const model::Result<uint64_t> job = (back ? core::startUndo : core::startRedo)(m_workspace, group);
    if (!job) // the core has forgotten the group, and with it all older ones
    {
        m_groups.clear();
        m_done = 0;
        return endStep();
    }
    m_progress.follow(*job, [this, back](const core::Job & job) {
        tell(describeChange(job, back ? "settings.undone" : "settings.redone"));
        endStep();
    }, PROGRESS);
}
}
