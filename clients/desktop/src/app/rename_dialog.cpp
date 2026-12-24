#include "app/rename_dialog.h"

#include <algorithm>
#include <charconv>
#include <ranges>
#include <utility>
#include <core/file_system.h>
#include "logic/file_messages.h"

namespace desktop
{
namespace
{
constexpr int64_t LARGEST_NUMBER = 999'999'999;
constexpr size_t SOME = 4; /// more than are named, so that the list ends with dots

std::optional<int64_t> numberIn(std::string text)
{
    std::erase(text, ' ');
    int64_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    const bool is_valid = error == std::errc() && end == text.data() + text.size() && number >= 0 && number <= LARGEST_NUMBER;
    return is_valid ? std::optional(number) : std::nullopt;
}

std::string_view textOf(core::NumberPart number)
{
    switch (number)
    {
    case core::NumberPart::None: return "rename_group.no_number";
    case core::NumberPart::Original: return "rename_group.original";
    case core::NumberPart::Counter: return "rename_group.counter";
    }
    std::unreachable();
}

std::string_view textOf(core::NameProblem problem)
{
    switch (problem)
    {
    case core::NameProblem::None: return {};
    case core::NameProblem::NotFound: return "rename_group.file_missing";
    case core::NameProblem::Unreadable: return "rename_group.unreadable";
    case core::NameProblem::NoCaptureTime: return "rename_group.no_time";
    case core::NameProblem::NoNumber: return "rename_group.name_without_number";
    case core::NameProblem::NotAllowed: return "rename_group.not_allowed";
    }
    std::unreachable();
}
}

RenameDialog::RenameDialog(core::Workspace & workspace, Dialogs & dialogs, ChangeSteps & steps,
    common::RenameSettings settings, Callbacks callbacks) :
    m_workspace(workspace),
    m_dialogs(dialogs),
    m_steps(steps),
    m_settings(settings),
    m_callbacks(std::move(callbacks))
{
}

RenameDialog::~RenameDialog()
{
    stopReading();
}

void RenameDialog::ask(std::vector<core::PhotoToName> photos)
{
    if (photos.empty())
        return;
    stopReading();
    m_question = {.photos = std::move(photos)};
    m_dialogs.show([this](const Texts & texts) { return describe(texts); });
    read();
    m_callbacks.on_change();
}

void RenameDialog::stopReading()
{
    if (m_stop)
        *m_stop = true;
    m_stop.reset();
}

void RenameDialog::read()
{
    stopReading();
    m_question.facts.reset();
    m_question.read = 0;
    m_stop = std::make_shared<std::atomic<bool>>(false);
    core::readNameFacts(m_workspace, m_question.photos, m_settings.has_date, m_stop,
        [this, stop = m_stop](size_t count) {
            if (*stop)
                return;
            m_question.read = std::max(m_question.read, count);
            m_callbacks.on_change();
        }, [this, stop = m_stop](model::Result<core::NameFacts> facts) {
            if (*stop || !facts)
                return;
            for (size_t i = 0; i < facts->photos.size(); ++i)
                m_question.photos[i] = {facts->photos[i].photo, facts->photos[i].capture_time};
            m_question.facts = std::move(*facts);
            plan();
        });
}

void RenameDialog::plan()
{
    m_callbacks.on_change();
    if (!m_question.facts)
        return;
    if (m_settings.has_date && !m_question.facts->has_times)
        return read();
    m_question.plan.clear();
    m_question.new_names = 0;
    m_question.numbered = {};
    m_question.problems.clear();
    m_question.wrong_pattern = nullptr;
    core::NamePattern pattern{m_settings.has_date, m_question.place, m_settings.number};
    if (pattern.number == core::NumberPart::Counter)
    {
        const std::optional<int64_t> first = numberIn(m_question.first_number);
        if (!first)
        {
            m_question.wrong_pattern = [](const Texts & texts) {
                return texts("export.wrong_size", {{"smallest", "0"}, {"largest", std::to_string(LARGEST_NUMBER)}});
            };
            return;
        }
        pattern.first_number = *first;
    }
    auto plan = core::planNames(*m_question.facts, pattern);
    if (!plan)
    {
        m_question.wrong_pattern = [](const Texts & texts) { return texts("rename_group.no_parts"); };
        return;
    }
    const auto add = [](Problem & problem, const model::PhotoId & photo) {
        if (++problem.count <= SOME)
            problem.first.push_back(photo);
    };
    for (const core::PlannedName & name : *plan)
    {
        m_question.new_names += name.isChange();
        if (name.isChange() && name.has_suffix)
            add(m_question.numbered, name.new_photo);
        if (name.problem != core::NameProblem::None)
            add(m_question.problems[name.problem], name.photo);
    }
    m_question.plan = std::move(*plan);
}

void RenameDialog::setNumber(core::NumberPart number)
{
    m_settings.number = number;
    plan();
}

DialogContent RenameDialog::describe(const Texts & texts)
{
    const auto close = [this] {
        stopReading();
        m_dialogs.close();
    };
    DialogField date{.label = texts("rename_group.date"), .is_on = m_settings.has_date, .toggle = [this](bool is_on) {
        m_settings.has_date = is_on;
        plan();
    }};
    DialogField place{.label = texts("rename_group.place"), .text = m_question.place, .enter = [this](const std::string & text) {
        if (text == m_question.place)
            return;
        m_question.place = text;
        plan();
    }, .is_long = true};
    DialogField number{.label = texts("rename_group.number"), .choice = texts(textOf(m_settings.number)), .list = [this, &texts] {
        std::vector<MenuItem> items;
        for (const core::NumberPart part : {core::NumberPart::Original, core::NumberPart::Counter, core::NumberPart::None})
            items.push_back({.label = texts(textOf(part)), .action = [this, part] { setNumber(part); },
                .is_chosen = m_settings.number == part});
        return items;
    }};
    if (m_settings.number == core::NumberPart::Counter)
    {
        number.text = m_question.first_number;
        number.ending = texts("rename_group.first_number");
        number.enter = [this](const std::string & text) {
            if (text == m_question.first_number)
                return;
            m_question.first_number = text;
            plan();
        };
    }
    DialogContent content{.title = texts.counted("rename_group.title", m_question.photos.size()),
        .lines = {texts("rename_group.others")},
        .fields = {std::move(date), std::move(place), std::move(number)},
        .problem = problems(texts),
        .list = names(texts),
        .buttons = {{.label = texts("button.rename"), .action = [this] { start(); }, .is_default = true,
                        .is_enabled = m_question.facts && m_question.new_names > 0},
            {.label = texts("button.cancel"), .action = close}},
        .cancel = close};
    if (!m_question.facts && m_question.read > 0)
        content.progress = float(m_question.read) / float(m_question.photos.size());
    return content;
}

DialogList RenameDialog::names(const Texts & texts) const
{
    DialogList list{.most = m_question.photos.size()};
    if (!m_question.facts)
    {
        list.title = m_question.read > 0 ? texts("rename_group.reading") : std::string();
        return list;
    }
    if (m_question.wrong_pattern)
        return list;
    list.title = m_question.new_names == 0 && m_question.problems.empty() ? texts("rename_group.nothing_new") :
        texts("rename_group.names", {{"count", texts.count(m_question.new_names)}, {"all", texts.count(m_question.plan.size())}});
    if (const Problem & numbered = m_question.numbered; numbered.count > 0)
        list.title += " " + texts.counted("rename_group.numbered", numbered.count);
    list.count = m_question.plan.size();
    list.row = [this, &texts](size_t i) {
        const core::PlannedName & name = m_question.plan[i];
        const bool has_problem = name.problem != core::NameProblem::None;
        return DialogRow{core::toUtf8(name.photo.path.filename()),
            has_problem ? texts(textOf(name.problem)) : core::toUtf8(name.new_photo.path.filename()), has_problem};
    };
    return list;
}

std::string RenameDialog::problems(const Texts & texts) const
{
    if (!m_question.facts)
        return {};
    if (m_question.wrong_pattern)
        return m_question.wrong_pattern(texts);
    std::string result;
    for (const auto & [problem, photos] : m_question.problems)
        result += (result.empty() ? "" : "\n") + texts.counted("rename_group.left_out", photos.count,
            {{"reason", texts(textOf(problem))}, {"names", namesOf(photos.first)}});
    if (m_question.problems.contains(core::NameProblem::NotAllowed))
        result += "\n" + texts("error.wrong_name");
    return result;
}

void RenameDialog::start()
{
    if (!m_question.facts || m_question.new_names == 0)
        return;
    std::vector<core::PlannedName> names = std::move(m_question.plan);
    std::erase_if(names, [](const core::PlannedName & name) { return !name.isChange(); });
    m_question = {};
    m_dialogs.close();
    m_callbacks.save(m_settings);
    m_steps.add([this, names = std::move(names)] {
        const model::Result<uint64_t> job = core::startRenaming(m_workspace, names);
        if (!job)
        {
            m_callbacks.tell(whyNotRenamed({}, job.error()));
            return m_steps.end();
        }
        m_steps.follow(*job, [this](const core::Job & job) {
            if (std::ranges::any_of(job.items, [](const core::JobItem & item) { return item.result && *item.result; }))
                m_steps.remember(job.group, [](const core::Job & step, bool back) { return describeRenaming(step, back); });
            return describeRenaming(job, false);
        });
    });
}
}
