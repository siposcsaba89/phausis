#include <app/backup_tasks.h>

#include <utility>
#include <core/file_system.h>
#include <core/looks.h>
#include <app/dialogs.h>
#include <logic/log_error.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
std::string whyNotRead(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::Unsupported: return "backup.newer";
    case model::ErrorCode::NotFound:
    case model::ErrorCode::AccessDenied: return "backup.no_access";
    default: return "backup.damaged";
    }
}

std::string countsText(const Texts & texts, const common::RestoredBackup::Counts & counts)
{
    std::string text;
    for (const auto & [key, count] : {std::pair("backup.added", counts.added), {"backup.renamed", counts.renamed},
             {"backup.same", counts.same}, {"backup.kept", counts.kept}, {"backup.unusable", counts.unusable}})
        if (count > 0)
            text += (text.empty() ? "" : ", ") + texts(key, {{"count", texts.count(count)}});
    return text;
}

std::vector<DialogRow> rowsOf(const Texts & texts, const common::Backup & backup)
{
    return {{texts("backup.presets"), texts.count(backup.presets.size())}, {texts("backup.looks"), texts.count(backup.looks.size())},
        {texts("backup.imported"), texts.count(backup.imported.size())}, {texts("backup.edits"), texts.count(backup.edits.size())}};
}
}

BackupTasks::BackupTasks(const Shared & shared) : m_shared(shared), m_places{.settings_file = shared.settings.file()}
{
}

BackupTasks::~BackupTasks()
{
    if (m_restored)
        m_shared.settings.change([backup = *m_restored](common::Settings & settings) {
            const common::Settings restored = common::restoredSettings(settings, backup);
            settings.gallery = restored.gallery;
            settings.editor = restored.editor;
            settings.exporting = restored.exporting;
            settings.renaming = restored.renaming;
            settings.importing = restored.importing;
        });
}

std::vector<DialogField> BackupTasks::settings(const Texts & texts)
{
    return {{.label = texts("backup.back_up"), .note = texts("backup.back_up_note"), .button = texts("backup.choose_folder"),
                .press = [this] {
                    if (isReady())
                        m_shared.choose_folder({}, m_alive.guard([this](const fs::path & folder) { write(folder); }));
                }},
        {.label = texts("backup.restore"), .note = texts("backup.restore_note"), .button = texts("backup.choose_file"),
            .press = [this] {
                if (isReady())
                    m_shared.choose_file(m_shared.texts("backup.file_type"), "zip",
                        m_alive.guard([this](const fs::path & file) { read(file); }));
            }}};
}

bool BackupTasks::isReady() const
{
    return m_shared.finish_edits();
}

std::function<void()> BackupTasks::closing() const
{
    return [this] { m_shared.dialogs.close(); };
}

void BackupTasks::write(const fs::path & folder)
{
    showWaiting("backup.writing");
    m_shared.workspace.saveNow();
    auto done = m_shared.workspace.onMainThread<model::Result<common::WrittenBackup>>(m_alive.guard(
        [this](const model::Result<common::WrittenBackup> & written) {
            if (written)
                return showWritten(*written);
            logError("The backup was not written", written.error());
            showProblem("backup.back_up", written.error().code == model::ErrorCode::AccessDenied ? "backup.folder_locked" : "backup.not_written");
        }));
    m_shared.workspace.services().workers->run(core::WorkKind::Load, [places = m_places, folder, files = m_shared.workspace.services().disk,
        done = std::move(done)] { done(common::writeBackup(places, folder, files)); });
}

void BackupTasks::showWritten(const common::WrittenBackup & written)
{
    m_shared.dialogs.show([this, written](const Texts & texts) {
        DialogContent content{.title = texts("backup.written"),
            .lines = {core::toUtf8(written.file), texts("backup.copy_photos")},
            .rows = rowsOf(texts, written.content),
            .buttons = {{.label = texts("button.close"), .action = closing(), .is_default = true}},
            .cancel = closing()};
        if (written.left_out > 0)
            content.problem = texts("backup.left_out", {{"count", texts.count(written.left_out)}});
        return content;
    });
    m_shared.redraw();
}

void BackupTasks::read(const fs::path & file)
{
    showWaiting("backup.reading");
    auto done = m_shared.workspace.onMainThread<model::Result<common::Backup>>(m_alive.guard([this](model::Result<common::Backup> backup) {
        if (backup)
            return ask(std::make_shared<const common::Backup>(std::move(*backup)));
        logError("The backup was not read", backup.error());
        showProblem("backup.restore", whyNotRead(backup.error().code));
    }));
    m_shared.workspace.services().workers->run(core::WorkKind::Load, [places = m_places, file, files = m_shared.workspace.services().disk,
        done = std::move(done)] { done(common::readBackup(places, file, *files)); });
}

void BackupTasks::ask(std::shared_ptr<const common::Backup> backup)
{
    const auto with_settings = std::make_shared<bool>(false);
    m_shared.dialogs.show([this, backup, with_settings](const Texts & texts) {
        DialogContent content{.title = texts("backup.restore"),
            .lines = {texts("backup.made", {{"date", backup->date}, {"version", backup->version}}), texts("backup.only_adds")},
            .rows = rowsOf(texts, *backup),
            .buttons = {{.label = texts("backup.restore_now"), .action = [=, this] { restore(backup, *with_settings); }, .is_default = true},
                {.label = texts("button.cancel"), .action = closing()}},
            .cancel = closing()};
        if (!backup->edits.empty())
            content.lines.push_back(texts("backup.edits_need_place"));
        if (backup->settings)
        {
            content.lines.push_back(texts("backup.with_settings_note"));
            content.fields = {{.label = texts("backup.with_settings"), .is_on = *with_settings,
                .toggle = [with_settings](bool is_on) { *with_settings = is_on; }}};
        }
        return content;
    });
    m_shared.redraw();
}

void BackupTasks::restore(std::shared_ptr<const common::Backup> backup, bool with_settings)
{
    struct Answer
    {
        common::RestoredBackup restored;
        std::optional<common::Settings> settings;
    };
    showWaiting("backup.restoring");
    m_shared.workspace.saveNow();
    auto done = m_shared.workspace.onMainThread<Answer>(m_alive.guard([this](const Answer & answer) {
        if (answer.settings)
        {
            m_restored = answer.settings;
            m_shared.settings.change([backup = *m_restored](common::Settings & settings) {
                settings = common::restoredSettings(settings, backup);
            });
        }
        finish(answer.restored);
    }));
    m_shared.workspace.services().workers->run(core::WorkKind::Save, [places = m_places, backup, with_settings,
        files = m_shared.workspace.services().disk, done = std::move(done)] {
        Answer answer{.restored = common::restoreBackup(places, *backup, *files)};
        if (with_settings && backup->settings && !answer.restored.problem)
            answer.settings = common::withoutMissingFolders(*backup->settings, *files);
        done(std::move(answer));
    });
}

void BackupTasks::finish(const common::RestoredBackup & restored)
{
    core::listLooks(m_shared.workspace, {});
    m_shared.dialogs.show([this, restored, needs_restart = m_restored || restored.edits.added > 0](const Texts & texts) {
        DialogContent content{.title = texts(restored.problem ? "backup.partly_restored" : "backup.restored"),
            .problem = restored.problem ? texts("backup.not_complete") : std::string(),
            .buttons = {{.label = texts("button.close"), .action = closing(), .is_default = true}},
            .cancel = closing()};
        for (const auto & [key, counts] : {std::pair("backup.presets", restored.presets), {"backup.looks", restored.looks},
                 {"backup.imported", restored.imported}, {"backup.edits", restored.edits}})
            if (const std::string text = countsText(texts, counts); !text.empty())
                content.fields.push_back({.label = texts(key), .note = text});
        if (content.fields.empty() && !restored.problem)
            content.lines.push_back(texts("backup.nothing"));
        if (needs_restart)
            content.lines.push_back(texts("backup.restart"));
        return content;
    });
    m_shared.redraw();
}

void BackupTasks::showWaiting(std::string text)
{
    m_shared.dialogs.show([text = std::move(text)](const Texts & texts) {
        return DialogContent{.title = texts(text), .lines = {texts("backup.wait")},
            .buttons = {{.label = texts("button.close"), .action = [] {}, .is_enabled = false}},
            .cancel = [] {}};
    });
    m_shared.redraw();
}

void BackupTasks::showProblem(std::string title, std::string text)
{
    m_shared.dialogs.show([this, title = std::move(title), text = std::move(text)](const Texts & texts) {
        return DialogContent{.title = texts(title), .problem = texts(text),
            .buttons = {{.label = texts("button.close"), .action = closing(), .is_default = true}},
            .cancel = closing()};
    });
    m_shared.redraw();
}
}
