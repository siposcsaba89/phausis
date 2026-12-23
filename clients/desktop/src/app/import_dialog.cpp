#include "app/import_dialog.h"

#include <algorithm>
#include <array>
#include <utility>
#include <core/file_system.h>
#include <core/import_source.h>
#include "logic/file_messages.h"
#include "logic/folder_tree.h"
#include "logic/messages.h"
#include "logic/photo_listing.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr std::array<std::string_view, 5> FORMATS = {core::DEFAULT_FOLDER_FORMAT, "{year}/{year}-{month}-{day}",
    "{year}/{month}/{day}", "{year}/{year}_{month}", "{year}_{month}_{day}"};
constexpr size_t VISIBLE_DAYS = 8;
/// A card can be announced before its files can be read.
constexpr std::chrono::seconds SECOND_LOOK{2};

std::string_view nameOf(core::PairChoice files)
{
    switch (files)
    {
    case core::PairChoice::Raw: return "import.only_raw";
    case core::PairChoice::Jpeg: return "import.only_jpeg";
    default: return "import.raw_and_jpeg";
    }
}

bool isSame(const core::ImportTarget & a, const core::ImportTarget & b)
{
    return a.folder == b.folder && a.format == b.format;
}

/// The newest one is the first row.
const core::ImportDay & dayAt(const core::ImportCounts & counts, size_t row)
{
    return counts.days[counts.days.size() - 1 - row];
}
}

ImportDialog::ImportDialog(core::Workspace & workspace, Dialogs & dialogs, JobProgress & progress, common::ImportSettings settings,
    Callbacks callbacks) :
    m_workspace(workspace),
    m_dialogs(dialogs),
    m_progress(progress),
    m_settings(std::move(settings)),
    m_callbacks(std::move(callbacks))
{
    if (!m_workspace.services().places)
        return;
    const auto look = m_workspace.onMainThread<bool>([this, alive = std::weak_ptr(m_alive)](bool) {
        if (!alive.lock())
            return;
        refreshPlaces();
        m_look_again = std::chrono::steady_clock::now() + SECOND_LOOK;
    });
    m_watch = m_workspace.services().places->watch([look] { look(true); });
    refreshPlaces();
}

ImportDialog::~ImportDialog()
{
    m_watch.reset();
    m_alive.reset();
    stopList();
}

std::string ImportDialog::foundPlace() const
{
    return m_places.empty() ? std::string() : m_places.front().name;
}

void ImportDialog::refreshPlaces()
{
    core::listPlaces(m_workspace, [this, alive = std::weak_ptr(m_alive)](const model::Result<std::vector<core::ImportPlace>> & places) {
        if (alive.lock())
            takePlaces(places.value_or(std::vector<core::ImportPlace>()));
    });
}

void ImportDialog::update()
{
    if (m_look_again && *m_look_again <= std::chrono::steady_clock::now())
    {
        m_look_again.reset();
        refreshPlaces();
    }
}

std::optional<core::Time> ImportDialog::nextDeadline() const
{
    return m_look_again;
}

bool ImportDialog::isAsking() const
{
    return m_question.dialog != 0 && m_question.dialog == m_dialogs.number();
}

bool ImportDialog::isReady() const
{
    return isAsking() && m_question.list && !m_question.is_working && isSame(m_question.listed_for, target());
}

bool ImportDialog::hasFormat() const
{
    return core::exampleOf(m_settings.folder_format).has_value();
}

core::ImportTarget ImportDialog::target() const
{
    return {m_settings.folder.value_or(fs::path()), hasFormat() ? m_settings.folder_format : std::string(core::DEFAULT_FOLDER_FORMAT)};
}

ImportChoice ImportDialog::choice() const
{
    return {m_settings.files, m_settings.videos, m_question.left_out, m_question.leaves_out_unknown};
}

void ImportDialog::ask()
{
    if (m_is_running)
        return;
    stopList();
    m_question = {};
    if (!hasFormat())
        m_settings.folder_format = core::DEFAULT_FOLDER_FORMAT;
    if (!std::ranges::contains(FORMATS, m_settings.folder_format))
        m_question.own_format = m_settings.folder_format;
    m_dialogs.show([this](const Texts & texts) { return describe(texts); });
    m_question.dialog = m_dialogs.number();
    if (!m_places.empty())
        choosePlace(m_places.front());
    refreshPlaces();
    m_callbacks.on_change();
}

void ImportDialog::takePlaces(const std::vector<core::ImportPlace> & places)
{
    if (places == m_places)
        return;
    m_places = places;
    if (isAsking() && !m_question.is_answered)
    {
        const std::optional<core::ImportPlace> & chosen = m_question.place;
        const bool is_gone = chosen && !chosen->camera.empty() && !std::ranges::contains(m_places, *chosen);
        if (is_gone)
        {
            stopList();
            m_question.place.reset();
            m_question.list_problem = nullptr;
        }
        if (!m_question.place && !m_places.empty())
            choosePlace(m_places.front());
    }
    m_callbacks.on_change();
}

void ImportDialog::choosePlace(core::ImportPlace place)
{
    m_question.place = std::move(place);
    m_question.left_out.clear();
    m_question.leaves_out_unknown = false;
    m_question.news = nullptr;
    readList();
}

void ImportDialog::useSource(const fs::path & folder)
{
    choosePlace({.name = core::toUtf8(folder), .folder = folder});
}

void ImportDialog::stopList()
{
    if (m_question.stop)
        *m_question.stop = true;
    m_question.stop.reset();
    m_question.source.reset();
    m_question.list.reset();
    m_question.marked.reset();
    m_question.counts = {};
    m_question.is_working = false;
    ++m_question.list_number;
}

void ImportDialog::readList()
{
    stopList();
    m_question.problem = nullptr;
    m_question.list_problem = nullptr;
    m_question.source = core::openPlace(m_workspace.services(), *m_question.place);
    m_question.stop = std::make_shared<std::atomic<bool>>(false);
    m_question.listed_for = target();
    m_question.is_working = true;
    const auto is_wanted = [this, alive = std::weak_ptr(m_alive), number = m_question.list_number] {
        return alive.lock() && m_question.list_number == number && isAsking();
    };
    core::listImport(m_workspace, m_question.source, m_question.listed_for, m_question.stop,
        [this, is_wanted](core::ImportCounts counts) {
            if (!is_wanted())
                return;
            m_question.counts = std::move(counts);
            m_callbacks.on_change();
        },
        [this, is_wanted](model::Result<core::ImportList> list) {
            if (!is_wanted())
                return;
            m_question.is_working = false;
            if (list)
                takeList(std::move(*list));
            else
            {
                m_question.counts = {};
                m_question.list_problem = whyNotListed(list.error());
            }
            m_callbacks.on_change();
        });
    m_callbacks.on_change();
}

void ImportDialog::takeList(core::ImportList list)
{
    m_question.counts = list.counts;
    m_question.list = std::move(list);
    followTarget();
}

void ImportDialog::followTarget()
{
    if (!m_question.list || m_question.is_working || isSame(m_question.listed_for, target()))
        return;
    m_question.listed_for = target();
    m_question.is_working = true;
    core::changeTarget(m_workspace, *m_question.list, m_question.listed_for, [this, alive = std::weak_ptr(m_alive),
        number = m_question.list_number](model::Result<core::ImportList> list) {
        if (!alive.lock() || m_question.list_number != number || !isAsking())
            return;
        m_question.is_working = false;
        if (list)
            takeList(std::move(*list));
        else
            m_question.problem = whyNotStarted(list.error());
        m_callbacks.on_change();
    });
}

void ImportDialog::useFolder(const fs::path & folder)
{
    m_settings.folder = folder;
    m_question.problem = nullptr;
    followTarget();
    m_callbacks.on_change();
}

void ImportDialog::close()
{
    stopList();
    m_dialogs.close();
}

DialogContent ImportDialog::describe(const Texts & texts)
{
    const bool is_choosing = !m_question.is_answered;
    const ImportChoice chosen = choice();
    const core::FileAmount wanted = chosen.wantedFiles(m_question.counts);
    std::vector<DialogField> fields{describeSource(texts)};
    if (m_question.list && m_question.counts.remembered == 0 && is_choosing)
        fields.push_back({.label = texts("import.present"), .note = texts("import.present_note"),
            .button = texts("import.read"), .press = [this] { readCollection(); }});
    fields.push_back({.label = texts("import.copy"), .choice = texts(nameOf(m_settings.files)),
        .list = [this, &texts] { return filesToCopy(texts); }});
    fields.push_back({.label = texts("import.folder"), .note = m_settings.folder ? core::toUtf8(*m_settings.folder) :
            texts("import.folder_note"),
        .choice = m_settings.folder ? folderLabel(*m_settings.folder) : texts("import.no_folder"),
        .list = [this, &texts] {
            std::vector<MenuItem> items;
            if (m_settings.folder)
                items.push_back({.label = core::toUtf8(*m_settings.folder), .action = [] {}, .is_chosen = true});
            items.push_back({.label = texts("import.choose_folder"),
                .action = [this] {
                    chooseFolder(m_settings.folder.value_or(fs::path()), [this](const fs::path & folder) { useFolder(folder); });
                },
                .starts_group = !items.empty()});
            return items;
        }});
    fields.push_back(describeFormat(texts));
    if (m_settings.files != core::PairChoice::Raw)
        fields.push_back({.label = texts("import.jpegs_in_subfolder", {{"folder", JPEG_FOLDER}}),
            .is_on = m_settings.jpegs_in_subfolder, .toggle = [this](bool on) { m_settings.jpegs_in_subfolder = on; }});
    fields.push_back({.label = texts("import.videos"), .is_on = m_settings.videos,
        .toggle = [this](bool on) { m_settings.videos = on; }});
    if (m_question.marked)
        fields.push_back({.label = texts("import.marked"), .note = texts.counted("import.marked_note", m_question.marked->files.size()),
            .button = texts("import.take_back"), .press = [this] { mark(false); }});

    const bool can_act = is_choosing && isReady() && wanted.files > 0;
    const auto close_dialog = [this] { close(); };
    DialogContent content{.title = texts("import.title"), .is_wide = true, .fields = std::move(fields),
        .problem = m_question.problem ? m_question.problem(texts) : std::string(),
        .rows = describeCounts(texts, m_question.counts, chosen),
        .list = describeDays(texts),
        .buttons = {{.label = texts("import.mark"), .action = [this] { mark(true); }, .is_enabled = can_act},
            {.label = can_act ? texts.counted("import.start", wanted.files) : texts("topbar.import"), .action = [this] { start(); },
                .is_default = true, .is_enabled = can_act && m_settings.folder && hasFormat()},
            {.label = texts("button.cancel"), .action = close_dialog}},
        .cancel = close_dialog};
    if (m_question.news)
        content.lines.push_back(m_question.news(texts));
    return content;
}

DialogField ImportDialog::describeSource(const Texts & texts)
{
    DialogField field{.label = texts("import.source"),
        .choice = m_question.place ? m_question.place->name : texts("import.no_source"),
        .list = [this, &texts] { return sources(texts); }};
    if (!m_question.place)
        field.note = texts("import.no_source_note");
    else if (m_question.list_problem)
    {
        field.note = m_question.list_problem(texts);
        field.button = texts("import.try_again");
        field.press = [this] { readList(); };
    }
    else if (!m_question.list)
    {
        size_t found = m_question.counts.known().files + m_question.counts.newFiles().chosen(core::PairChoice::Both).files;
        field.note = texts.counted(m_question.place->camera.empty() ? "import.looking" : "import.looking_in_camera", found);
    }
    else if (choice().wantedFiles(m_question.counts).files == 0)
        field.note = texts(std::ranges::any_of(m_question.counts.days, [&](const core::ImportDay & day) {
            return choice().newFiles(day).files > 0;
        }) ? "import.nothing_chosen" : "import.all_known");
    return field;
}

DialogField ImportDialog::describeFormat(const Texts & texts)
{
    const auto example = core::exampleOf(m_settings.folder_format);
    DialogField field{.label = texts("import.format"),
        .choice = m_question.own_format ? texts("import.own_format") : example.value_or(std::string()),
        .list = [this, &texts] { return formats(texts); }};
    if (!m_question.own_format)
        return field;
    field.note = example ? texts("import.example", {{"example", *example}}) :
        texts("import.wrong_format", {{"parts", "{year}, {month}, {day}"}});
    field.text = *m_question.own_format;
    field.is_long = true;
    field.enter = [this](const std::string & text) {
        if (!m_question.own_format || text == *m_question.own_format)
            return;
        m_question.own_format = text;
        m_settings.folder_format = text;
        m_question.problem = nullptr;
        followTarget();
    };
    return field;
}

DialogList ImportDialog::describeDays(const Texts & texts) const
{
    const core::ImportCounts & counts = m_question.counts;
    const bool has_all = counts.days.size() > 1;
    return {.title = texts("import.days"),
        .most = VISIBLE_DAYS,
        .count = counts.days.size() + (has_all ? 1 : 0),
        .row = [this, &texts, &counts, has_all](size_t row) {
            const ImportChoice chosen = choice();
            if (!has_all || row > 0)
                return describeDay(texts, dayAt(counts, row - (has_all ? 1 : 0)), chosen, m_question.listed_for.folder);
            const ImportChoice all{chosen.files, chosen.videos};
            const core::FileAmount files = all.wantedFiles(counts);
            return DialogRow{.label = texts("import.all_days"), .value = files.files > 0 ? amountText(texts, files) : std::string(),
                .has_check = files.files > 0, .is_on = files == chosen.wantedFiles(counts)};
        },
        .toggle = m_question.is_answered ? std::function<void(size_t)>() :
            [this](size_t row) { const_cast<ImportDialog *>(this)->toggleRow(row); }};
}

void ImportDialog::toggleRow(size_t row)
{
    const std::vector<core::ImportDay> & days = m_question.counts.days;
    const auto want = [&](const core::ImportDay & day, bool is_wanted) {
        if (!day.day)
            m_question.leaves_out_unknown = !is_wanted;
        else if (is_wanted)
            m_question.left_out.erase(*day.day);
        else
            m_question.left_out.insert(*day.day);
    };
    if (days.size() > 1 && row == 0)
    {
        const ImportChoice now = choice();
        const bool has_all = std::ranges::all_of(days, [&](const core::ImportDay & day) {
            return now.isWanted(day) || now.newFiles(day).files == 0;
        });
        for (const core::ImportDay & day : days)
            want(day, !has_all);
    }
    else if (const size_t day = row - (days.size() > 1 ? 1 : 0); day < days.size())
        want(dayAt(m_question.counts, day), !choice().isWanted(dayAt(m_question.counts, day)));
}

std::vector<MenuItem> ImportDialog::sources(const Texts & texts)
{
    std::vector<MenuItem> items;
    for (const core::ImportPlace & place : m_places)
        items.push_back({.label = place.name, .action = [this, place] { choosePlace(place); },
            .is_chosen = m_question.place == place});
    if (m_question.place && !std::ranges::contains(m_places, *m_question.place))
        items.push_back({.label = m_question.place->name, .action = [] {}, .is_chosen = true});
    items.push_back({.label = texts("import.choose_folder"),
        .action = [this] {
            chooseFolder(m_question.place ? m_question.place->folder : fs::path(), [this](const fs::path & folder) { useSource(folder); });
        },
        .starts_group = !items.empty()});
    return items;
}

std::vector<MenuItem> ImportDialog::filesToCopy(const Texts & texts)
{
    std::vector<MenuItem> items;
    for (const core::PairChoice files : {core::PairChoice::Both, core::PairChoice::Raw, core::PairChoice::Jpeg})
        items.push_back({.label = texts(nameOf(files)), .action = [this, files] { m_settings.files = files; },
            .is_chosen = m_settings.files == files});
    return items;
}

std::vector<MenuItem> ImportDialog::formats(const Texts & texts)
{
    std::vector<MenuItem> items;
    for (const std::string_view format : FORMATS)
        items.push_back({.label = core::exampleOf(format).value_or(std::string()),
            .action = [this, format] {
                m_question.own_format.reset();
                m_settings.folder_format = format;
                m_question.problem = nullptr;
                followTarget();
            },
            .is_chosen = !m_question.own_format && m_settings.folder_format == format});
    items.push_back({.label = texts("import.own_format"),
        .action = [this] {
            if (!m_question.own_format)
                m_question.own_format = m_settings.folder_format;
        },
        .starts_group = true, .is_chosen = m_question.own_format.has_value()});
    return items;
}

void ImportDialog::chooseFolder(const fs::path & start, std::function<void(fs::path)> chosen)
{
    m_callbacks.choose_folder(start, [this, alive = std::weak_ptr(m_alive), number = m_dialogs.number(), chosen](const fs::path & folder) {
        if (alive.lock() && m_dialogs.number() == number && !m_question.is_answered)
            chosen(folder);
    });
}

void ImportDialog::mark(bool imported)
{
    if (!m_question.list || m_question.is_working || (!imported && !m_question.marked))
        return;
    if (imported)
    {
        const ImportChoice chosen = choice();
        Marked marked{.videos = m_settings.videos};
        for (const core::ImportDay & day : m_question.counts.days)
            if (day.day && chosen.isWanted(day))
                marked.days.insert(*day.day);
        for (size_t i = 0; i < m_question.list->files.size(); ++i)
            if (const core::ListedImport & file = m_question.list->files[i]; file.day && marked.days.contains(*file.day) &&
                !file.is_remembered && (marked.videos || !file.is_video))
                marked.files.push_back(i);
        m_question.marked = std::move(marked);
    }
    m_question.is_working = true;
    m_question.problem = nullptr;
    core::markDays(m_workspace, *m_question.list, m_question.marked->days, m_question.marked->videos, imported,
        [this, imported, alive = std::weak_ptr(m_alive), number = m_question.list_number](const model::Result<size_t> & done) {
            if (!alive.lock() || m_question.list_number != number || !isAsking())
                return;
            m_question.is_working = false;
            if (!done)
                m_question.problem = simple("import.not_marked");
            else
                for (const size_t file : m_question.marked->files)
                    m_question.list->files[file].is_remembered = imported;
            if (imported != done.has_value())
                m_question.marked.reset();
            m_question.listed_for = {.folder = {}, .format = {}};
            followTarget();
            m_callbacks.on_change();
        });
    m_callbacks.on_change();
}

void ImportDialog::readCollection()
{
    const auto read = [this](const fs::path & folder) {
        m_settings.folder = folder;
        const auto started = core::startReadingCollection(m_workspace, folder);
        if (!started)
        {
            m_question.problem = whyNotRead(started.error());
            return m_callbacks.on_change();
        }
        m_callbacks.save(m_settings);
        const std::optional<core::ImportPlace> place = m_question.place;
        stopList();
        m_is_running = true;
        m_progress.follow(*started, [this, place](const core::Job & job) {
            m_is_running = false;
            ask();
            if (place && m_question.place != place)
                choosePlace(*place);
            m_question.news = describeCollection(job);
        }, {.hint = "import.reading_hint"});
    };
    if (m_settings.folder)
        read(*m_settings.folder);
    else
        chooseFolder({}, read);
}

void ImportDialog::start()
{
    if (m_question.is_answered || !isReady())
        return;
    m_question.is_answered = true;
    m_question.problem = nullptr;
    core::startImport(m_workspace, m_question.source, core::choosePhotos(*m_question.list, choice().selection(m_question.counts)),
        {target(), m_settings.jpegs_in_subfolder},
        [this, alive = std::weak_ptr(m_alive)](const model::Result<uint64_t> & job) {
            if (!alive.lock())
                return;
            if (!job)
            {
                m_question.is_answered = false;
                m_question.problem = whyNotStarted(job.error());
                return m_callbacks.on_change();
            }
            m_callbacks.save(m_settings);
            m_is_running = true;
            m_progress.follow(*job, [this](const core::Job & ended) { finish(ended); }, {.hint = "import.running_hint"});
        });
    m_callbacks.on_change();
}

void ImportDialog::finish(const core::Job & job)
{
    m_is_running = false;
    stopList();
    m_callbacks.show_photos(job, *m_settings.folder);
    const auto close = [this] { m_dialogs.close(); };
    m_dialogs.show([this, job, close](const Texts & texts) {
        DialogContent content = describeImport(texts, job);
        content.cancel = close;
        content.buttons.push_back({.label = texts("button.close"), .action = close, .is_default = true});
        if (isSourceGone(job) || job.cancelled)
            content.buttons.push_back({.label = texts("import.go_on"), .action = [this] { ask(); }});
        return content;
    });
    m_callbacks.on_change();
}
}
