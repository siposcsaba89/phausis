#include "app/job_progress.h"

#include <algorithm>
#include <utility>
#include <model/append.h>
#include "logic/file_messages.h"

namespace desktop
{
JobProgress::JobProgress(core::Workspace & workspace, Dialogs & dialogs, std::function<void()> on_change) :
    m_workspace(workspace),
    m_dialogs(dialogs),
    m_on_change(std::move(on_change)),
    m_subscription(workspace.subscribe([this](const core::Event & event) { handle(event); }))
{
}

JobProgress::~JobProgress()
{
    m_workspace.unsubscribe(m_subscription);
}

void JobProgress::follow(uint64_t number, std::function<void(const core::Job &)> ended, ProgressOptions options)
{
    const core::Job * job = m_workspace.jobs().find(number);
    if (!job || job->isFinished())
        return ended(job ? core::Job(*job) : core::Job());
    Running & running = m_running[number] = {.ended = std::move(ended), .hint = options.hint, .on_hide = std::move(options.on_hide),
        .on_progress = std::move(options.on_progress), .details = std::move(options.details)};
    if (options.has_dialog && options.pause.count() > 0)
        running.show_at = std::chrono::steady_clock::now() + options.pause;
    else if (options.has_dialog)
        show(number, running);
    m_on_change();
}

void JobProgress::showAgain(uint64_t number)
{
    if (const auto running = m_running.find(number); running != m_running.end())
        show(number, running->second);
    m_on_change();
}

void JobProgress::show(uint64_t number, Running & running)
{
    const auto cancel = [this, number] {
        static_cast<void>(m_workspace.jobs().cancel(number));
        m_on_change();
    };
    std::function<void()> hide;
    if (running.on_hide)
        hide = [this, number] {
            const auto hidden = m_running.find(number);
            if (hidden == m_running.end())
                return;
            hidden->second.dialog = 0;
            m_dialogs.close();
            hidden->second.on_hide();
            m_on_change();
        };
    m_dialogs.show([this, number, cancel, hide, hint = running.hint, details = running.details](const Texts & texts) {
        const core::Job * job = m_workspace.jobs().find(number);
        if (!job)
            return DialogContent{};
        DialogContent content = describeProgress(texts, *job, cancel);
        if (!hint.empty())
        {
            content.lines.insert(content.lines.begin(), texts(hint));
            content.progress = job->progress();
        }
        if (details)
            model::append(content.lines, details(texts));
        if (hide)
        {
            content.buttons.front().is_default = false;
            content.buttons.insert(content.buttons.begin(), {.label = texts("progress.background"), .action = hide, .is_default = true});
            content.cancel = hide;
        }
        return content;
    });
    running.show_at.reset();
    running.dialog = m_dialogs.number();
}

void JobProgress::update()
{
    if (m_running.empty())
        return;
    const core::Time now = std::chrono::steady_clock::now();
    for (auto & [number, running] : m_running)
        if (running.show_at && *running.show_at <= now)
        {
            if (m_dialogs.isDialog())
                running.show_at.reset();
            else
                show(number, running);
            m_on_change();
        }
}

std::optional<core::Time> JobProgress::nextDeadline() const
{
    std::optional<core::Time> next;
    for (const auto & [number, running] : m_running)
        if (running.show_at && (!next || *running.show_at < *next))
            next = running.show_at;
    return next;
}

void JobProgress::handle(const core::Event & event)
{
    if (event.type != core::EventType::JobChanged)
        return;
    const auto running = m_running.find(event.job);
    if (running == m_running.end())
        return;
    const core::Job * job = m_workspace.jobs().find(event.job);
    if (!job || job->isFinished())
    {
        const core::Job last = job ? *job : core::Job();
        const Running ended = std::move(running->second);
        m_running.erase(running);
        if (ended.dialog != 0 && ended.dialog == m_dialogs.number())
            m_dialogs.close();
        ended.ended(last);
    }
    else if (running->second.on_progress)
        running->second.on_progress(*job);
    m_on_change();
}
}
