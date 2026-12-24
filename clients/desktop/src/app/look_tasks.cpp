#include "app/look_tasks.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <core/document.h>
#include <core/file_system.h>
#include "app/dialogs.h"
#include "app/job_progress.h"
#include "logic/editor.h"
#include "logic/folder_tree.h"
#include "logic/gallery.h"
#include "logic/look_messages.h"
#include "logic/messages.h"

namespace fs = std::filesystem;

namespace desktop
{
struct LookTasks::Question
{
    std::optional<fs::path> folder;
    bool with_subfolders = true;
    uint64_t dialog = 0;
    uint64_t job = 0; /// the search, or 0
    std::shared_ptr<const core::CheckedLookPhotos> found = {};
    size_t group = 0;
    std::optional<std::string> camera = {}; /// the user has photos of it open
    std::optional<std::string> style = {};
    Message problem = {};
};

LookTasks::LookTasks(const Shared & shared, gpu::Graphics & graphics) :
    m_shared(shared), m_question(std::make_shared<Question>()), m_pictures(shared, graphics), m_list(shared, [this] { learn(); })
{
}

void LookTasks::extendList(model::ParamId setting, std::vector<MenuItem> & items)
{
    if (setting == model::ParamId::profile)
        items.push_back({.label = m_shared.texts("look.learn"), .action = [this] { learn(); }, .starts_group = true});
}

std::vector<DialogField> LookTasks::settings(const Texts & texts)
{
    return {{.label = texts("look.settings"), .button = texts("look.settings_learn"), .press = [this] { learn(); }},
        {.label = texts("look.own"), .button = texts("look.settings_list"), .press = [this] { m_list.open(); }}};
}

void LookTasks::learn()
{
    if (!m_shared.finish_edits())
        return;
    *m_question = {};
    const core::Document * document = m_shared.is_in_gallery() ? nullptr : m_shared.editor.document();
    if (document)
    {
        m_question->folder = document->photo().path.parent_path();
        m_question->camera = document->info().metadata.model;
        m_question->style = document->info().metadata.picture_style;
    }
    else
        m_question->folder = m_shared.gallery.folder();
    ask();
}

void LookTasks::ask()
{
    m_shared.dialogs.show([this](const Texts & texts) { return describe(texts); });
    m_question->dialog = m_shared.dialogs.number();
    if (m_question->folder)
        search();
    m_shared.redraw();
}

void LookTasks::stopSearch()
{
    if (const uint64_t job = std::exchange(m_question->job, 0))
        static_cast<void>(m_shared.workspace.jobs().cancel(job));
}

void LookTasks::useFolder(const fs::path & folder)
{
    m_question->folder = folder;
    m_question->problem = nullptr;
    search();
}

void LookTasks::search()
{
    stopSearch();
    m_question->found.reset();
    const auto job = core::startCheckingLookPhotos(m_shared.workspace, {{}, m_question->folder, m_question->with_subfolders});
    if (!job)
        m_question->problem = whyNotLearned(job.error());
    else
    {
        m_question->job = *job;
        m_shared.progress.follow(*job, [this](const core::Job & ended) { takePhotos(ended); }, {.has_dialog = false});
    }
    m_shared.redraw();
}

void LookTasks::takePhotos(const core::Job & job)
{
    if (job.number != m_question->job || m_question->dialog != m_shared.dialogs.number())
        return;
    m_question->job = 0;
    const auto & result = *job.items.front().result;
    if (!result)
    {
        m_question->problem = whyNotLearned(result.error());
        return;
    }
    m_question->found = result->checked;
    const model::LookSurvey & survey = m_question->found->survey;
    const auto is_open = std::ranges::find_if(survey.groups, [this](const model::LookGroup & group) {
        return m_question->camera && std::ranges::contains(group.cameras, *m_question->camera) &&
            group.picture_style == m_question->style && canLearn(group);
    });
    m_question->group = is_open != survey.groups.end() ? size_t(is_open - survey.groups.begin()) : survey.suggested.value_or(0);
}

DialogContent LookTasks::describe(const Texts & texts)
{
    const auto close = [this] {
        stopSearch();
        m_shared.dialogs.close();
    };
    const bool can_start = m_question->found && !m_question->found->survey.groups.empty() &&
        canLearn(m_question->found->survey.groups[m_question->group]);
    DialogContent content{.title = texts("look.title"), .lines = {texts("look.explanation")},
        .fields = {describeFolder(texts), {.label = texts("look.subfolders"), .is_on = m_question->with_subfolders,
            .toggle = [this](bool on) {
                m_question->with_subfolders = on;
                if (m_question->folder)
                    useFolder(*m_question->folder);
            }}},
        .problem = m_question->problem ? m_question->problem(texts) : std::string(),
        .buttons = {{.label = texts("button.start"), .action = [this] { start(); }, .is_default = true, .is_enabled = can_start},
            {.label = texts("button.cancel"), .action = close}},
        .cancel = close};
    if (m_question->job != 0)
        describeSearch(texts, content);
    else if (m_question->found)
        describeGroups(texts, content);
    return content;
}

DialogField LookTasks::describeFolder(const Texts & texts)
{
    const std::optional<fs::path> & folder = m_question->folder;
    return {.label = texts("look.folder"), .note = folder ? core::toUtf8(*folder) : texts("look.folder_note"),
        .choice = folder ? folderLabel(*folder) : texts("look.no_folder"),
        .list = [this, &texts] {
            std::vector<MenuItem> items;
            if (m_question->folder)
                items.push_back({.label = core::toUtf8(*m_question->folder), .action = [] {}, .is_chosen = true});
            items.push_back({.label = texts("look.choose_folder"), .action = [this] {
                m_shared.choose_folder(m_question->folder.value_or(fs::path()), m_alive.guard(
                    [this, number = m_shared.dialogs.number()](const fs::path & chosen) {
                        if (m_shared.dialogs.number() == number)
                            useFolder(chosen);
                    }));
            }, .starts_group = !items.empty()});
            return items;
        }};
}

void LookTasks::describeSearch(const Texts & texts, DialogContent & content) const
{
    const core::Job * job = m_shared.workspace.jobs().find(m_question->job);
    const std::string stage = job ? describeStage(texts, job->items.front().stage) : std::string();
    content.fields.push_back({.label = texts("look.photos"), .value = stage.empty() ? texts("look.looking") : stage});
    content.progress = job ? job->progress() : 0.0f;
}

void LookTasks::describeGroups(const Texts & texts, DialogContent & content)
{
    const model::LookSurvey & survey = m_question->found->survey;
    if (survey.groups.empty())
    {
        content.problem = texts(m_question->found->found == 0 ? "look.nothing_found" : "look.none_usable");
        content.rows = countSkipped(texts, survey.skipped);
        return;
    }
    const model::LookGroup & chosen = survey.groups[m_question->group];
    content.fields.push_back({.label = texts("look.camera"), .choice = chosen.cameras.front(), .list = [this, &texts] {
        const auto & groups = m_question->found->survey.groups;
        const std::string & current = groups[m_question->group].cameras.front();
        std::vector<MenuItem> items;
        for (size_t i = 0; i < groups.size(); ++i)
        {
            const std::string & camera = groups[i].cameras.front();
            if (std::ranges::contains(items, camera, &MenuItem::label))
                continue;
            size_t photos = 0;
            for (const model::LookGroup & group : groups)
                photos += group.cameras.front() == camera ? group.photo_count : 0;
            items.push_back({.label = camera, .action = [this, i] { m_question->group = i; }, .keys = texts.count(photos),
                .is_chosen = camera == current});
        }
        return items;
    }});
    content.fields.push_back({.label = texts("look.style"), .note = describeGroup(texts, chosen),
        .choice = styleName(texts, chosen.picture_style), .list = [this, &texts] {
        const auto & groups = m_question->found->survey.groups;
        std::vector<MenuItem> items;
        for (size_t i = 0; i < groups.size(); ++i)
            if (groups[i].cameras == groups[m_question->group].cameras)
                items.push_back({.label = styleName(texts, groups[i].picture_style), .action = [this, i] { m_question->group = i; },
                    .keys = texts.count(groups[i].photo_count), .is_chosen = i == m_question->group});
        return items;
    }});
    if (const std::string help = whatWouldHelp(texts, chosen); !help.empty())
        content.fields.push_back({.label = texts("look.would_help"), .value = help});
}

void LookTasks::start()
{
    const model::LookGroup & group = m_question->found->survey.groups[m_question->group];
    m_question->camera = group.cameras.front();
    m_question->style = group.picture_style;
    const auto job = core::startLearningLook(m_shared.workspace, {{}, m_question->folder, m_question->with_subfolders},
        {group.cameras.front(), group.picture_style.value_or(std::string(core::UNKNOWN_STYLE)),
            firstLabel(m_shared.texts, group.picture_style)});
    if (!job)
    {
        m_question->problem = whyNotLearned(job.error());
        return m_shared.redraw();
    }
    m_shared.progress.follow(*job, [this](const core::Job & ended) { finish(ended); }, {.hint = "look.running_hint"});
}

void LookTasks::finish(const core::Job & job)
{
    const auto & result = *job.items.front().result;
    if (result)
        return showResult(result->learned, 0);
    if (!job.cancelled)
        m_question->problem = whyNotLearned(result.error());
    ask();
}

void LookTasks::showResult(Learned learned, size_t example)
{
    const std::vector<model::PhotoId> & examples = learned->report.examples;
    if (learned->saved && !examples.empty())
        m_pictures.show(examples[example], learned->saved->id);
    m_shared.dialogs.show([this, learned, example](const Texts & texts) {
        DialogContent content = describeLearned(texts, *learned);
        const size_t count = learned->report.examples.size();
        if (learned->saved && count > 0)
        {
            content.is_wide = true;
            content.pictures = m_pictures.describe(texts);
            const auto number = [&texts, count](size_t i) {
                return texts("look.example_choice", {{"number", texts.count(i + 1)}, {"count", texts.count(count)}});
            };
            content.fields.push_back({.label = texts("look.example"), .choice = number(example), .list = [this, learned, example, count, number] {
                std::vector<MenuItem> items;
                for (size_t i = 0; i < count; ++i)
                    items.push_back({.label = number(i), .action = [this, learned, i] { showResult(learned, i); }, .is_chosen = i == example});
                return items;
            }});
        }
        if (const size_t left_out = learned->report.skipped.size(); left_out > 0)
            content.fields.push_back({.label = texts("look.left_out"), .button = texts.counted("look.show_left_out", left_out),
                .press = [this, learned, example] { showLeftOut(learned, example); }});
        if (learned->saved)
        {
            const model::SavedLook & look = *learned->saved;
            const bool is_recommended = isRecommended(*learned);
            const auto keep = [this, look] { answer(look, false); };
            if (look.picture_style)
                content.buttons.push_back({.label = texts("look.use"), .action = [this, look] { answer(look, true); },
                    .is_default = is_recommended});
            content.buttons.push_back({.label = texts("look.keep"), .action = keep, .is_default = !is_recommended});
            content.buttons.push_back({.label = texts("button.delete"), .action = [this, look] { remove(look); }});
            content.cancel = keep;
        }
        else
        {
            content.cancel = [this] { m_shared.dialogs.close(); };
            content.buttons = {{.label = texts("look.other_photos"), .action = [this] { ask(); }, .is_default = true},
                {.label = texts("button.close"), .action = content.cancel}};
        }
        return content;
    });
    m_shared.redraw();
}

void LookTasks::showLeftOut(Learned learned, size_t example)
{
    m_pictures.hide();
    m_shared.dialogs.show([this, learned, example, rows = describeSkipped(m_shared.texts, learned->report.skipped)](const Texts & texts) {
        const auto back = [this, learned, example] { showResult(learned, example); };
        return DialogContent{.title = texts("look.left_out"),
            .list = DialogList{.count = rows.size(), .row = [&rows](size_t row) { return rows[row]; }, .is_tall = true},
            .buttons = {{.label = texts("button.back"), .action = back, .is_default = true}},
            .cancel = back};
    });
    m_shared.redraw();
}

void LookTasks::answer(const model::SavedLook & look, bool is_used)
{
    m_pictures.hide();
    m_shared.dialogs.close();
    if (is_used)
        core::useLook(m_shared.workspace, look.id, true, m_alive.guard([this, look](const model::Result<void> & used) {
            m_shared.tell(used ? lookInUse(look) : whyNotChanged(used.error()));
            m_shared.redraw();
        }));
    else
        m_shared.tell(aboutLook("look.kept", look));
    m_shared.redraw();
}

void LookTasks::remove(const model::SavedLook & look)
{
    m_pictures.hide();
    m_shared.dialogs.close();
    core::deleteLook(m_shared.workspace, look.id, m_alive.guard([this, look](const model::Result<void> & deleted) {
        m_shared.tell(deleted ? aboutLook("look.deleted", look) : whyNotChanged(deleted.error()));
        m_shared.redraw();
    }));
}
}
