#include <app/update_tasks.h>

#include <thread>
#include <utility>
#include <SDL3/SDL_misc.h>
#include <app/dialogs.h>
#include <log/log.h>

namespace desktop
{
namespace
{
int64_t unixNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
}

UpdateTasks::UpdateTasks(const Shared & shared, std::optional<UpdateSource> source) : m_shared(shared), m_source(std::move(source))
{
}

void UpdateTasks::addActions(Actions & actions)
{
    actions.add("accept_update", {[this] { accept(); }});
    actions.add("refuse_update", {[this] { refuse(); }});
}

std::optional<bool> UpdateTasks::isAllowed() const
{
    return m_shared.settings.now().updates.is_allowed;
}

bool UpdateTasks::canDisturb() const
{
    return m_shared.is_in_gallery() && !m_shared.is_large() && !m_shared.dialogs.isOpen() && m_shared.workspace.jobs().isIdle();
}

void UpdateTasks::update()
{
    const core::Time now = std::chrono::steady_clock::now();
    if (!m_source || m_is_looking || now < m_start + m_source->first_check_after)
        return;
    if (isCheckDue(isAllowed(), m_shared.settings.now().updates.last_check_unix_time, unixNow()))
        return look(false);
    if (m_offer != Offer::None || !canDisturb())
        return;
    if (!isAllowed() && now >= m_start + m_source->question_after)
        m_offer = Offer::Question;
    else if (m_is_unannounced && isAllowed().value_or(false))
        m_offer = Offer::Version;
    else
        return;
    m_shared.redraw();
}

std::optional<core::Time> UpdateTasks::nextDeadline() const
{
    if (!m_source || isAllowed() == false)
        return std::nullopt;
    const core::Time due = m_start + (isAllowed() ? m_source->first_check_after : m_source->question_after);
    return due > std::chrono::steady_clock::now() ? std::optional(due) : std::nullopt;
}

void UpdateTasks::describe(WindowContent & content) const
{
    if (m_offer == Offer::None || !m_shared.is_in_gallery() || m_shared.is_large())
        return;
    const Texts & texts = m_shared.texts;
    const bool is_question = m_offer == Offer::Question;
    content.update_text = is_question ? texts("updates.question") : texts("updates.found", {{"version", m_found->version}});
    content.update_yes = texts(is_question ? "updates.yes" : "updates.open");
    content.update_no = texts(is_question ? "updates.no" : "updates.skip");
}

std::vector<DialogField> UpdateTasks::settings(const Texts & texts)
{
    if (!m_source)
        return {};
    const std::string answer = m_is_looking && m_is_wanted ? texts("updates.looking") :
        m_found ? texts("updates.found", {{"version", m_found->version}}) :
        m_answer_key.empty() ? std::string() : texts(m_answer_key);
    return {{.label = texts("updates.allow"),
            .note = texts("updates.allow_note"),
            .is_on = isAllowed().value_or(false),
            .toggle = [this](bool is_on) { allow(is_on); }},
        {.label = texts("updates.version"),
            .note = answer,
            .button = texts(m_found ? "updates.open" : "updates.look"),
            .press = [this] { m_found ? openPage() : look(true); }}};
}

void UpdateTasks::accept()
{
    if (m_offer == Offer::Question)
        return allow(true);
    if (m_offer != Offer::Version)
        return;
    openPage();
    m_offer = Offer::None;
    m_is_unannounced = false;
    m_shared.redraw();
}

void UpdateTasks::refuse()
{
    if (m_offer == Offer::Question)
        return allow(false);
    if (m_offer != Offer::Version)
        return;
    m_offer = Offer::None;
    m_is_unannounced = false;
    m_shared.settings.change([version = m_found->version](common::Settings & settings) { settings.updates.skipped_version = version; });
    m_shared.redraw();
}

void UpdateTasks::allow(bool is_allowed)
{
    m_offer = Offer::None;
    m_shared.settings.change([is_allowed](common::Settings & settings) { settings.updates.is_allowed = is_allowed; });
    m_shared.redraw();
}

void UpdateTasks::look(bool is_wanted)
{
    m_is_wanted |= is_wanted;
    m_shared.redraw();
    if (std::exchange(m_is_looking, true))
        return;
    m_answer_key = {};
    m_shared.settings.changeLater([now = unixNow()](common::Settings & settings) { settings.updates.last_check_unix_time = now; },
        [this](std::function<void()> write) { m_shared.workspace.services().workers->run(core::WorkKind::Save, std::move(write)); });
    auto done = m_shared.workspace.onMainThread<Found>(m_alive.guard([this](const Found & found) { finish(found); }));
    std::thread([read = m_source->read, installed = m_source->installed, done = std::move(done)] {
        done(read(installed.address).and_then([&](const std::string & text) { return findNewVersion(text, installed); }));
    }).detach();
}

void UpdateTasks::finish(const Found & found)
{
    m_is_looking = false;
    const bool is_wanted = std::exchange(m_is_wanted, false);
    if (!found)
    {
        logging::info("Newer versions were not found out: {}", found.error().message);
        if (is_wanted)
            m_answer_key = found.error().code == model::ErrorCode::Unsupported ? "updates.no_curl" : "updates.failed";
        return m_shared.redraw();
    }
    m_found = *found;
    if (m_found)
    {
        const std::string & skipped = m_shared.settings.now().updates.skipped_version;
        m_is_unannounced = !is_wanted && isAllowed().value_or(false) && skipped != m_found->version && !isNewer(skipped, m_found->version);
    }
    else
    {
        m_is_unannounced = false;
        if (m_offer == Offer::Version)
            m_offer = Offer::None;
        if (is_wanted)
            m_answer_key = "updates.newest";
    }
    m_shared.redraw();
}

void UpdateTasks::openPage() const
{
    SDL_OpenURL(m_found->page.c_str());
}
}
