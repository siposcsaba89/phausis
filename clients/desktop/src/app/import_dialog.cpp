#include "app/import_dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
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

size_t copiedFiles(const core::Job & job)
{
    return size_t(std::ranges::count_if(job.items, [](const core::JobItem & item) { return item.result && *item.result && !(*item.result)->was_there; }));
}

/// Nothing to tell but the number.
bool isPlain(const core::Job & job)
{
    return isComplete(job) && copiedFiles(job) > 0 &&
        std::ranges::all_of(job.items, [](const core::JobItem & item) { return (*item.result)->note.empty(); });
}

bool isSame(const core::ImportTarget & a, const core::ImportTarget & b)
{
    return a.folder == b.folder && a.format == b.format && a.offers_lost == b.offers_lost;
}

}

ImportDialog::ImportDialog(const Shared & shared, ShowPhotos show_photos) :
    m_shared(shared),
    m_workspace(shared.workspace),
    m_dialogs(shared.dialogs),
    m_progress(shared.progress),
    m_settings(shared.settings.now().importing),
    m_show_photos(std::move(show_photos))
{
    if (!canFindPlaces())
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

void ImportDialog::addActions(Actions & actions)
{
    actions.add("import", {[this] { ask(); }});
    actions.add("show_import", {[this] { showEnded(); }});
    actions.add("dismiss_import", {[this] { dismissNotice(); }});
}

bool ImportDialog::dismissNotice()
{
    if (!m_ended || !m_notice.isShown())
        return false;
    if (isPlain(*m_ended))
        m_ended.reset();
    stopTelling();
    return true;
}

void ImportDialog::stopTelling()
{
    m_notice.hide();
    m_shared.redraw();
}

void ImportDialog::describe(WindowContent & content) const
{
    content.import_place = m_places.empty() ? std::string() : m_places.front().name;
    content.import_tip = content.import_place.empty() ? m_shared.texts("topbar.import_tip") :
        m_shared.texts("topbar.import_from_tip", {{"name", content.import_place}});
    const core::Job * job = m_hidden ? m_workspace.jobs().find(*m_hidden) : nullptr;
    content.import_label = job ? m_shared.texts("topbar.importing", {{"percent", m_shared.texts.count(size_t(job->progress() * 100.0f))}}) :
        m_shared.texts(!m_ended ? "topbar.import" : isComplete(*m_ended) ? "import.done" : "topbar.import_incomplete");
    if (job || m_ended)
        content.import_tip = job ? describeCopying(*job) : m_shared.texts("topbar.imported_tip");
    if (m_ended && m_notice.isShown())
    {
        const size_t copied = copiedFiles(*m_ended);
        content.import_text = !isComplete(*m_ended) ? m_shared.texts("import.ended_notice") :
            copied == 0 ? m_shared.texts("import.nothing_new_notice") : doneNotice(m_shared.texts, *m_ended);
        content.import_show = m_shared.texts(isPlain(*m_ended) ? "import.show_photos" : "import.show_details");
    }
    content.import_progress = job ? std::format("{:.0f}%", job->progress() * 100.0f) : std::string();
}

std::string ImportDialog::describeCopying(const core::Job & job) const
{
    const Texts & texts = m_shared.texts;
    const std::string tip = texts("topbar.importing_tip", {{"done", texts.count(job.finishedItems())}, {"count", texts.count(job.items.size())}});
    const std::string left = describeTimeLeft(texts, m_speed);
    return tip + (left.empty() ? "" : " ") + left + " " + texts("topbar.importing_click");
}

void ImportDialog::handle(const SDL_Event & event)
{
    if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
        refreshPlaces();
    m_notice.handle(event);
}

void ImportDialog::refreshPlaces()
{
    core::listPlaces(m_workspace, [this, alive = std::weak_ptr(m_alive)](const model::Result<std::vector<core::ImportPlace>> & places) {
        if (alive.lock())
            takePlaces(places.value_or(std::vector<core::ImportPlace>()));
    });
}

void ImportDialog::search()
{
    if (!canFindPlaces())
        return;
    m_search_end = std::chrono::steady_clock::now() + m_workspace.services().places->searchTime();
    refreshPlaces();
    m_shared.redraw();
}

void ImportDialog::update()
{
    if (m_search_end && *m_search_end <= std::chrono::steady_clock::now())
    {
        m_search_end.reset();
        m_shared.redraw();
    }
    if (m_look_again && *m_look_again <= std::chrono::steady_clock::now())
    {
        m_look_again.reset();
        refreshPlaces();
    }
    if (m_notice.update())
        m_shared.redraw();
}

std::optional<core::Time> ImportDialog::nextDeadline() const
{
    std::optional<core::Time> first = m_notice.nextDeadline();
    for (const std::optional<core::Time> & other : {m_look_again, m_search_end})
        if (other && (!first || *other < *first))
            first = other;
    return first;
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
    return {m_settings.folder.value_or(fs::path()), hasFormat() ? m_settings.folder_format : std::string(core::DEFAULT_FOLDER_FORMAT),
        m_question.offers_lost};
}

void ImportDialog::updateChoice(bool is_new_list)
{
    ImportChoice & choice = m_question.choice;
    if (!is_new_list && choice.files == m_settings.files && choice.videos == m_settings.videos)
        return;
    choice.files = m_settings.files;
    choice.videos = m_settings.videos;
    m_question.photos.reset();
    if (!m_question.list)
        return;
    m_question.photos.emplace(*m_question.list, choice.files, choice.videos);
    m_question.photos->count(choice);
}

void ImportDialog::forgetChoice()
{
    m_question.choice = {.files = m_settings.files, .videos = m_settings.videos};
    m_question.open.clear();
    m_question.last_photo.reset();
    m_question.last_day.reset();
}

const core::ImportDay * ImportDialog::dayOf(size_t row) const
{
    const std::vector<core::ImportDay> & days = m_question.counts.days;
    const size_t before = days.size() > 1 ? 1 : 0;
    // The newest one comes first.
    return row < before || row >= days.size() + before ? nullptr : &days[days.size() - 1 - (row - before)];
}

void ImportDialog::ask()
{
    if (m_hidden)
        return m_progress.showAgain(*std::exchange(m_hidden, std::nullopt));
    if (m_is_running)
        return;
    if (m_ended)
        return showEnded();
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
    else if (m_last_chosen)
        choosePlace(*m_last_chosen);
    search();
    m_shared.redraw();
}

void ImportDialog::takePlaces(const std::vector<core::ImportPlace> & places)
{
    if (places == m_places)
        return;
    const bool has_new = std::ranges::any_of(places, [&](const core::ImportPlace & place) { return !std::ranges::contains(m_places, place); });
    if (has_new && !m_notice.isShown() && m_ended && isPlain(*m_ended))
        m_ended.reset();
    const std::vector<core::ImportPlace> before = std::exchange(m_places, places);
    if (isAsking() && !m_question.is_answered)
    {
        const std::optional<core::ImportPlace> & chosen = m_question.place;
        const bool is_gone = chosen && !chosen->camera.empty() && std::ranges::contains(before, *chosen) && !std::ranges::contains(m_places, *chosen);
        if (is_gone)
        {
            stopList();
            m_question.place.reset();
            m_question.list_problem = nullptr;
        }
        if (!m_question.place && !m_places.empty())
            choosePlace(m_places.front());
    }
    m_shared.redraw();
}

void ImportDialog::choosePlace(core::ImportPlace place)
{
    m_question.place = std::move(place);
    forgetChoice();
    m_question.news = nullptr;
    readList();
}

void ImportDialog::useSource(const fs::path & folder)
{
    const core::ImportPlace place = core::chosenPlace(m_workspace.services(), folder);
    if (!canFindAllPlaces())
        m_last_chosen = place;
    choosePlace(place);
}

bool ImportDialog::canFindPlaces() const
{
    const auto & places = m_workspace.services().places;
    return places && places->canFind();
}

bool ImportDialog::canFindAllPlaces() const
{
    const auto & places = m_workspace.services().places;
    return places && places->canFindAll();
}

void ImportDialog::stopList()
{
    if (m_question.stop)
        *m_question.stop = true;
    m_question.stop.reset();
    m_question.thumbnails.reset();
    m_question.wanted.clear();
    if (isAsking())
        m_dialogs.dropPictures();
    m_question.source.reset();
    m_question.list.reset();
    m_question.photos.reset();
    m_question.choice.photos_left_out.clear();
    m_question.choice.files_left_out.clear();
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
            m_shared.redraw();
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
                m_last_chosen.reset();
            }
            m_shared.redraw();
        });
    m_shared.redraw();
}

void ImportDialog::takeList(core::ImportList list)
{
    m_question.counts = list.counts;
    m_question.list = std::move(list);
    leaveOutLost(m_question.choice, *m_question.list);
    updateChoice(true);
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
        m_shared.redraw();
    });
}

void ImportDialog::useFolder(const fs::path & folder)
{
    m_settings.folder = folder;
    m_question.problem = nullptr;
    followTarget();
    m_shared.redraw();
}

void ImportDialog::close()
{
    stopList();
    m_dialogs.close();
}

DialogContent ImportDialog::describe(const Texts & texts)
{
    const bool is_choosing = !m_question.is_answered;
    updateChoice();
    const ImportChoice & chosen = m_question.choice;
    const core::FileAmount wanted = chosen.wantedFiles(m_question.counts);
    const size_t photos = m_question.photos ? m_question.photos->wantedPhotos(chosen) : 0;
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
                    choose(m_shared.choose_folder, m_settings.folder.value_or(fs::path()), [this](const fs::path & folder) { useFolder(folder); });
                },
                .starts_group = !items.empty()});
            return items;
        }});
    fields.push_back(describeFormat(texts));
    if (m_settings.files != core::PairChoice::Raw)
        fields.push_back({.label = texts("import.jpegs_in_subfolder", {{"folder", std::string(core::JPEG_SUBFOLDER)}}),
            .is_on = m_settings.jpegs_in_subfolder, .toggle = [this](bool on) { m_settings.jpegs_in_subfolder = on; }});
    fields.push_back({.label = texts("import.videos"), .is_on = m_settings.videos,
        .toggle = [this](bool on) { m_settings.videos = on; }});
    if (const size_t lost = m_question.counts.lost.files; is_choosing && m_question.list && m_settings.folder && (lost > 0 || m_question.offers_lost))
        fields.push_back({.label = texts("import.offer_lost"), .note = texts.counted("import.offer_lost_note", lost),
            .is_on = m_question.offers_lost, .toggle = [this](bool on) {
                m_question.offers_lost = on;
                followTarget();
            }});
    if (m_question.marked)
        fields.push_back({.label = texts("import.marked"), .note = texts.counted("import.marked_note", m_question.marked->files.size()),
            .button = texts("import.take_back"), .press = [this] { mark(false); }});

    const bool can_act = is_choosing && isReady() && wanted.files > 0;
    const auto close_dialog = [this] { close(); };
    DialogContent content{.title = texts("import.title"), .is_wide = true, .fields = std::move(fields),
        .problem = m_question.problem ? m_question.problem(texts) : std::string(),
        .rows = describeCounts(texts, m_question.counts, chosen, photos),
        .list = describeDays(texts),
        .buttons = {{.label = texts("import.mark"), .action = [this] { mark(true); }, .is_enabled = can_act && !m_question.offers_lost},
            {.label = can_act ? startText(texts, wanted.files, photos) : texts("topbar.import"), .action = [this] { start(); },
                .is_default = true, .is_enabled = can_act && m_settings.folder && hasFormat()},
            {.label = texts("button.cancel"), .action = close_dialog}},
        .cancel = close_dialog};
    if (m_settings.folder && !m_workspace.services().disk->keepsDates(*m_settings.folder))
        content.lines.push_back(texts("import.no_dates"));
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
    {
        field.note = texts(m_search_end ? "import.searching" : canFindAllPlaces() ? "import.no_source_note" : "import.no_places_note");
        if (canFindPlaces() && !m_search_end)
        {
            field.button = texts("import.search_again");
            field.press = [this] { search(); };
        }
    }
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
    else if (m_question.choice.wantedFiles(m_question.counts).files == 0)
        field.note = texts(std::ranges::any_of(m_question.counts.days, [&](const core::ImportDay & day) {
            return m_question.choice.newFiles(day).files > 0;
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
    const auto photo_at = [this](size_t row, size_t tile) -> const ImportPhotos::Photo & {
        return m_question.photos->at(dayOf(row)->day)[tile];
    };
    ImportDialog * self = m_question.is_answered ? nullptr : const_cast<ImportDialog *>(this);
    DialogList list{.title = texts("import.days"),
        .count = counts.days.size() + (counts.days.size() > 1 ? 1 : 0),
        .row = [this, &texts, &counts](size_t row) {
            const ImportChoice & chosen = m_question.choice;
            if (const core::ImportDay * day = dayOf(row))
            {
                DialogRow described = describeDay(texts, *day, chosen, m_question.listed_for.folder);
                described.can_open = true;
                described.is_open = m_question.open.contains(day->day);
                return described;
            }
            const core::FileAmount files = ImportChoice{chosen.files, chosen.videos}.wantedFiles(counts), wanted = chosen.wantedFiles(counts);
            return DialogRow{.label = texts("import.all_days"), .value = files.files > 0 ? amountText(texts, wanted, files) : std::string(),
                .has_check = files.files > 0, .is_on = wanted.files > 0, .is_partly = wanted.files > 0 && files != wanted};
        },
        .is_tall = true,
        .tiles = [this](size_t row) {
            const core::ImportDay * day = dayOf(row);
            return day && m_question.photos && m_question.open.contains(day->day) ? m_question.photos->at(day->day).size() : 0;
        },
        .tile = [this, &texts, photo_at](size_t row, size_t tile) {
            return ImportPhotos::describe(texts, m_question.choice, dayOf(row)->day, photo_at(row, tile));
        }};
    if (!self)
        return list;
    list.toggle = [self](size_t row) { self->toggleRow(row); };
    list.open = [self](size_t row) { self->openRow(row); };
    list.toggle_to = [self](size_t row) { self->toggleToRow(row); };
    list.toggle_tile = [self](size_t row, size_t tile) { self->toggleTile(row, tile); };
    list.toggle_to_tile = [self](size_t row, size_t tile) { self->toggleToTile(row, tile); };
    list.want = [self](const std::vector<size_t> & photos) {
        self->m_question.wanted = photos;
        self->readThumbnails();
    };
    return list;
}

void ImportDialog::toggleRow(size_t row)
{
    const auto toggle = [&](const core::ImportDay & day) {
        if (m_question.photos)
            m_question.photos->toggleDay(m_question.choice, day);
        else
            m_question.choice.want(day.day, !m_question.choice.isWanted(day.day));
    };
    if (const core::ImportDay * day = dayOf(row))
    {
        m_question.last_day = day->day;
        return toggle(*day);
    }
    const auto has_all = [&](const core::ImportDay & day) {
        return m_question.choice.wantedFiles(day) == m_question.choice.newFiles(day);
    };
    const bool had_all = std::ranges::all_of(m_question.counts.days, has_all);
    for (const core::ImportDay & day : m_question.counts.days)
        if (m_question.choice.newFiles(day).files > 0 && (had_all || !has_all(day)))
            toggle(day);
}

void ImportDialog::toggleToRow(size_t row)
{
    const core::ImportDay * day = dayOf(row);
    const std::vector<core::ImportDay> & days = m_question.counts.days;
    const auto last = m_question.last_day ? std::ranges::find(days, *m_question.last_day, &core::ImportDay::day) : days.end();
    if (!day || !m_question.photos || last == days.end())
        return toggleRow(row);
    const bool is_wanted = m_question.choice.wantedFiles(*last).files > 0;
    const core::ImportDay * const from = &*last;
    for (const core::ImportDay * between = std::min(from, day); between <= std::max(from, day); ++between)
        m_question.photos->wantDay(m_question.choice, *between, is_wanted);
    m_question.last_day = day->day;
}

void ImportDialog::toggleTile(size_t row, size_t tile)
{
    const core::ImportDay * day = dayOf(row);
    if (!day || !m_question.photos || tile >= m_question.photos->at(day->day).size())
        return;
    m_question.last_photo = m_question.photos->at(day->day)[tile].photo;
    m_question.photos->toggle(m_question.choice, day->day, *m_question.last_photo);
}

/// The photos between them as they are seen, so those of closed days stay as they are.
void ImportDialog::toggleToTile(size_t row, size_t tile)
{
    std::vector<std::pair<ImportChoice::Day, size_t>> seen;
    std::optional<size_t> first, second;
    for (size_t i = 0; m_question.photos && i <= m_question.counts.days.size(); ++i)
    {
        const core::ImportDay * day = dayOf(i);
        if (!day || !m_question.open.contains(day->day))
            continue;
        const std::vector<ImportPhotos::Photo> & photos = m_question.photos->at(day->day);
        for (size_t j = 0; j < photos.size(); ++j)
        {
            if (photos[j].photo == m_question.last_photo)
                first = seen.size();
            if (i == row && j == tile)
                second = seen.size();
            seen.emplace_back(day->day, photos[j].photo);
        }
    }
    if (!first || !second)
        return toggleTile(row, tile);
    const bool is_wanted = ImportPhotos::isOn(m_question.choice, seen[*first].first, *m_question.photos->find(seen[*first].second));
    m_question.last_photo = seen[*second].second;
    m_question.photos->want(m_question.choice, {seen.begin() + ptrdiff_t(std::min(*first, *second)),
        seen.begin() + ptrdiff_t(std::max(*first, *second)) + 1}, is_wanted);
}

void ImportDialog::openRow(size_t row)
{
    if (const core::ImportDay * day = dayOf(row); day && !m_question.open.erase(day->day))
        m_question.open.insert(day->day);
}

void ImportDialog::readThumbnails()
{
    if (!m_question.list || !m_question.photos || !m_question.source || m_question.is_answered)
        return;
    if (!m_question.thumbnails)
    {
        const auto take = m_workspace.onMainThread<std::pair<size_t, model::Result<Thumbnail>>>([this, alive = std::weak_ptr(m_alive),
            number = m_question.list_number](std::pair<size_t, model::Result<Thumbnail>> found) {
            if (alive.lock() && m_question.list_number == number && isAsking())
                takeThumbnail(found.first, std::move(found.second));
        });
        m_question.thumbnails = std::make_unique<core::ImportThumbnails>(m_workspace, m_question.source,
            [take](size_t photo, model::Result<model::StoredThumbnail> stored) {
                take({photo, std::move(stored).and_then(prepared)});
            });
    }
    std::vector<core::ImportThumbnails::Wanted> wanted;
    for (const size_t number : m_question.wanted)
        if (const ImportPhotos::Photo * photo = m_question.photos->find(number))
        {
            wanted.push_back({number, {}});
            for (const size_t file : photo->files)
                wanted.back().files.push_back(m_question.list->files[file].file);
        }
    m_question.thumbnails->want(std::move(wanted));
}

void ImportDialog::takeThumbnail(size_t photo, model::Result<Thumbnail> thumbnail)
{
    if (m_question.thumbnails)
        m_question.thumbnails->taken(photo);
    m_dialogs.addPicture(photo, thumbnail ? std::optional(std::move(*thumbnail)) : std::nullopt);
    m_shared.redraw();
}

std::vector<MenuItem> ImportDialog::sources(const Texts & texts)
{
    std::vector<MenuItem> items;
    for (const core::ImportPlace & place : m_places)
        items.push_back({.label = place.name, .action = [this, place] { choosePlace(place); },
            .is_chosen = m_question.place == place});
    if (m_question.place && !std::ranges::contains(m_places, *m_question.place))
        items.push_back({.label = m_question.place->name, .action = [] {}, .is_chosen = true});
    items.push_back({.label = texts(canFindAllPlaces() ? "import.choose_folder" : "import.choose_place"),
        .action = [this] {
            choose(m_shared.choose_source, m_question.place ? m_question.place->folder : fs::path(),
                [this](const fs::path & folder) { useSource(folder); });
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

void ImportDialog::choose(const ChooseFolder & dialog, const fs::path & start, std::function<void(fs::path)> chosen)
{
    dialog(start, [this, alive = std::weak_ptr(m_alive), number = m_dialogs.number(), chosen](const fs::path & folder) {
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
        updateChoice();
        Marked marked{.photos = m_question.choice.selection(m_question.counts)};
        for (size_t i = 0; i < m_question.list->files.size(); ++i)
            if (const core::ListedImport & file = m_question.list->files[i]; file.day && marked.photos.contains(file) &&
                !file.is_remembered && (marked.photos.videos || !file.is_video))
                marked.files.push_back(i);
        m_question.marked = std::move(marked);
    }
    m_question.is_working = true;
    m_question.problem = nullptr;
    core::markPhotos(m_workspace, *m_question.list, m_question.marked->photos, imported,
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
            m_shared.redraw();
        });
    m_shared.redraw();
}

void ImportDialog::readCollection()
{
    const auto read = [this](const fs::path & folder) {
        m_settings.folder = folder;
        const auto started = core::startReadingCollection(m_workspace, folder);
        if (!started)
        {
            m_question.problem = whyNotRead(started.error());
            return m_shared.redraw();
        }
        m_shared.settings.change([importing = m_settings](common::Settings & settings) { settings.importing = importing; });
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
        choose(m_shared.choose_folder, {}, read);
}

void ImportDialog::start()
{
    if (m_question.is_answered || !isReady())
        return;
    updateChoice();
    m_question.is_answered = true;
    m_question.problem = nullptr;
    m_shared.redraw();
    if (!m_question.thumbnails)
        return copy();
    m_question.thumbnails->finish([this, alive = std::weak_ptr(m_alive), number = m_question.list_number](bool is_free) {
        if (!alive.lock() || m_question.list_number != number || !isAsking())
            return;
        if (is_free)
            return copy();
        m_question.is_answered = false;
        stopList();
        m_question.list_problem = whyNotListed({model::ErrorCode::Disconnected, "the source does not answer"});
        m_shared.redraw();
    });
}

void ImportDialog::copy()
{
    m_question.thumbnails.reset();
    std::vector<core::ImportPhoto> photos = core::choosePhotos(*m_question.list, m_question.choice.selection(m_question.counts));
    std::vector<uint64_t> sizes;
    for (const core::ImportPhoto & photo : photos)
        for (const core::ImportPhoto::File & file : photo.files)
            if (file.is_wanted)
                sizes.push_back(file.file.size);
    core::startImport(m_workspace, m_question.source, std::move(photos), {target(), m_settings.jpegs_in_subfolder},
        [this, sizes, alive = std::weak_ptr(m_alive)](const model::Result<uint64_t> & job) {
            if (!alive.lock())
                return;
            if (!job)
            {
                m_question.is_answered = false;
                m_question.problem = whyNotStarted(job.error());
                readThumbnails();
                return m_shared.redraw();
            }
            m_shared.settings.change([importing = m_settings](common::Settings & settings) { settings.importing = importing; });
            m_is_running = true;
            m_speed = CopySpeed(sizes);
            if (const core::Job * started = m_workspace.jobs().find(*job))
                m_speed.look(*started, std::chrono::steady_clock::now());
            m_progress.follow(*job, [this](const core::Job & ended) { finish(ended); }, {.hint = "import.running_hint",
                .on_hide = [this, number = *job] { m_hidden = number; },
                .on_progress = [this](const core::Job & running) { m_speed.look(running, std::chrono::steady_clock::now()); },
                .details = [this](const Texts & texts) { return describeSpeed(texts, m_speed); }});
        });
    m_shared.redraw();
}

void ImportDialog::finish(const core::Job & job)
{
    m_is_running = false;
    stopList();
    if (!m_hidden)
        return showResult(job);
    // The user may be in the middle of something else.
    m_hidden.reset();
    m_ended = job;
    m_notice.show();
    m_shared.redraw();
}

void ImportDialog::showEnded()
{
    if (!m_ended || !m_shared.finish_edits())
        return;
    const core::Job job = *std::exchange(m_ended, std::nullopt);
    stopTelling();
    if (!isPlain(job))
        return showResult(job);
    m_show_photos(job, *m_settings.folder);
    m_shared.redraw();
}

void ImportDialog::showResult(const core::Job & job)
{
    m_show_photos(job, *m_settings.folder);
    const auto close = [this] { m_dialogs.close(); };
    m_dialogs.show([this, job, close](const Texts & texts) {
        DialogContent content = describeImport(texts, job);
        content.cancel = close;
        content.buttons.push_back({.label = texts("button.close"), .action = close, .is_default = true});
        if (isSourceGone(job) || job.cancelled)
            content.buttons.push_back({.label = texts("import.go_on"), .action = [this] { ask(); }});
        return content;
    });
    m_shared.redraw();
}
}
