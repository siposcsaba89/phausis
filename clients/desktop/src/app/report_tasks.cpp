#include "app/report_tasks.h"

#include <utility>
#include <core/file_system.h>
#include "logic/log_error.h"

namespace desktop
{
ReportTasks::ReportTasks(core::Workspace & workspace, Dialogs & dialogs, Options options) :
    m_workspace(workspace), m_dialogs(dialogs), m_options(std::move(options))
{
}

void ReportTasks::ask()
{
    if (m_state.step != Step::Writing)
        m_state = {.files = common::findReportFiles(m_options.settings_file), .photo = m_options.photo()};
    m_dialogs.show([this](const Texts & texts) { return m_state.step == Step::Done ? describeDone(texts) : describe(texts); });
    m_options.on_change();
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
    m_options.on_change();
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
        content.rows.push_back({texts("report.settings"), "settings.json"});
    content.rows.push_back({texts("report.computer"), texts("report.computer_parts")});
    if (m_state.photo)
        content.fields = {{.label = texts("report.photo"),
            .note = texts("report.photo_note", {{"name", core::toUtf8(m_state.photo->path.filename())}}),
            .is_on = m_state.with_photo,
            .toggle = [this](bool is_on) { m_state.with_photo = is_on; }}};
    return content;
}

DialogContent ReportTasks::describeDone(const Texts & texts) const
{
    const auto close = [this] { m_dialogs.close(); };
    return {.title = texts("report.done"),
        .lines = {core::toUtf8(m_state.report.filename()), texts("report.send")},
        .buttons = {{.label = texts("button.close"), .action = close, .is_default = true}},
        .cancel = close};
}

void ReportTasks::write()
{
    if (m_state.step == Step::Writing)
        return;
    m_state.step = Step::Writing;
    m_state.has_failed = false;
    const common::ReportOptions options{.settings_file = m_options.settings_file, .folder = m_options.folder,
        .photo = m_state.with_photo ? m_state.photo : std::nullopt};
    auto done = m_workspace.onMainThread<model::Result<std::filesystem::path>>(
        [this, alive = std::weak_ptr(m_alive)](const model::Result<std::filesystem::path> & report) {
            if (alive.lock())
                finish(report);
        });
    m_workspace.services().workers->run(core::WorkKind::Load, [options, done = std::move(done)] {
        done(common::writeProblemReport(options));
    });
}

void ReportTasks::finish(const model::Result<std::filesystem::path> & report)
{
    m_state.step = report ? Step::Done : Step::Question;
    m_state.has_failed = !report;
    if (report)
    {
        m_state.report = *report;
        m_options.show_file(*report);
    }
    else
        logError("The problem report was not written", report.error());
    m_options.on_change();
}
}
