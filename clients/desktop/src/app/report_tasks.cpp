#include "app/report_tasks.h"

#include <utility>
#include <SDL3/SDL_misc.h>
#include <common/version.h>
#include <core/file_system.h>
#include <log/log.h>
#include <logic/feedback_page.h>
#include <logic/messages.h>
#include "logic/log_error.h"

namespace desktop
{
ReportTasks::ReportTasks(const Shared & shared, std::optional<std::filesystem::path> folder) :
    m_shared(shared), m_dialogs(shared.dialogs), m_folder(std::move(folder))
{
}

void ReportTasks::addActions(Actions & actions)
{
    actions.add("problem_report", {[this] {
        if (m_shared.finish_edits())
            ask();
    }});
    actions.add("feedback", {[this] { openPage(); }});
}

void ReportTasks::openPage() const
{
    const std::string page = feedbackPage(m_shared.texts.language(), common::version(), describeForFeedback(logging::facts()));
    if (!SDL_OpenURL(page.c_str()))
        m_shared.tell(simple("notice.no_feedback_page"));
}

void ReportTasks::ask()
{
    if (m_state.step != Step::Writing)
    {
        const Shared::Photos photos = m_shared.currentPhoto();
        m_state = {.files = common::findReportFiles(m_shared.settings.file()),
            .photo = photos.empty() ? std::nullopt : std::optional(photos.front())};
    }
    m_dialogs.show([this](const Texts & texts) { return m_state.step == Step::Done ? describeDone(texts) : describe(texts); });
    m_shared.redraw();
}

void ReportTasks::offerAfterCrash()
{
    m_dialogs.show([this](const Texts & texts) {
        const auto close = [this] { m_dialogs.close(); };
        return DialogContent{.title = texts("report.crash_title"),
            .lines = {texts("report.crash_help"), texts("report.crash_later")},
            .buttons = {{.label = texts("help.report"), .action = [this] { ask(); }, .is_default = true},
                {.label = texts("report.not_now"), .action = close}},
            .cancel = close};
    });
    m_shared.redraw();
}

DialogContent ReportTasks::describe(const Texts & texts)
{
    const auto close = [this] { m_dialogs.close(); };
    const bool is_writing = m_state.step == Step::Writing;
    DialogContent content{.title = texts("report.title"),
        .lines = {texts("report.purpose"), texts("report.privacy")},
        .problem = m_state.has_failed ? texts("report.failed") : std::string(),
        .rows = {{texts("report.logs"), texts.count(m_state.files.logs)},
            {texts("report.crashes"), texts.count(m_state.files.crash_files)}},
        .buttons = {{.label = texts(is_writing ? "report.writing" : "report.make"), .action = [this] { write(); },
                        .is_default = true, .is_enabled = !is_writing},
            {.label = texts("button.cancel"), .action = close}},
        .cancel = close};
    if (m_state.files.crash_files > 0)
        content.lines.push_back(texts("report.memory"));
    if (m_state.files.has_settings)
        content.rows.push_back({texts("report.settings"), core::toUtf8(m_shared.settings.file().filename())});
    content.rows.push_back({texts("report.computer"), texts("report.computer_parts")});
    if (m_state.photo)
        content.fields = {{.label = texts("report.photo", {{"name", core::toUtf8(m_state.photo->path.filename())}}),
            .is_on = m_state.with_photo,
            .toggle = [this](bool is_on) { m_state.with_photo = is_on; }}};
    return content;
}

DialogContent ReportTasks::describeDone(const Texts & texts) const
{
    const auto close = [this] { m_dialogs.close(); };
    return {.title = texts("report.done"),
        .lines = {core::toUtf8(m_state.report.filename()), texts("report.send"),
            texts(m_state.with_photo ? "report.public_with_photo" : "report.public")},
        .buttons = {{.label = texts("report.open_page"), .action = [this, close] { close(); openPage(); }, .is_default = true},
            {.label = texts("button.close"), .action = close}},
        .cancel = close};
}

void ReportTasks::write()
{
    if (m_state.step == Step::Writing)
        return;
    m_state.step = Step::Writing;
    m_state.has_failed = false;
    const common::ReportOptions options{.settings_file = m_shared.settings.file(), .folder = m_folder.value_or(common::desktopFolder()),
        .photo = m_state.with_photo ? m_state.photo : std::nullopt};
    auto done = m_shared.workspace.onMainThread<model::Result<std::filesystem::path>>(
        [this, alive = std::weak_ptr(m_alive)](const model::Result<std::filesystem::path> & report) {
            if (alive.lock())
                finish(report);
        });
    m_shared.workspace.services().workers->run(core::WorkKind::Load, [options, disk = m_shared.workspace.services().disk,
        done = std::move(done)] {
        done(common::writeProblemReport(options, disk));
    });
}

void ReportTasks::finish(const model::Result<std::filesystem::path> & report)
{
    m_state.step = report ? Step::Done : Step::Question;
    m_state.has_failed = !report;
    if (report)
    {
        m_state.report = *report;
        if (!m_folder)
            m_shared.showInExplorer(*report, false);
    }
    else
        logError("The problem report was not written", report.error());
    m_shared.redraw();
}
}
