#include "app/explorer.h"

#include <algorithm>
#include <utility>
#include <core/file_system.h>
#include "logic/log_error.h"
#include "logic/messages.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr size_t MOST_RECENT = 5;
constexpr std::chrono::milliseconds SAVE_DELAY{1000};
constexpr std::chrono::milliseconds LONGEST_LOOK{100}; /// then other work for the drive can come between
}

/// The folders with a row, and those around the favourites and the last folders. The thread of the watcher asks, so that changes elsewhere wake nobody.
struct Explorer::Rows
{
    std::mutex mutex;
    std::unordered_set<fs::path::string_type> folders;
};

Explorer::Explorer(core::Workspace & workspace, common::SettingsStore & store, const Texts & texts, Callbacks callbacks) :
    m_workspace(workspace),
    m_texts(texts),
    m_callbacks(std::move(callbacks)),
    m_post(workspace.onMainThread<std::function<void()>>([alive = std::weak_ptr(m_alive)](const auto & function) {
        if (alive.lock())
            function();
    })),
    m_store(store),
    m_settings(store.now().gallery),
    m_noted(m_settings),
    m_tree([this](const fs::path & folder) { load(folder); }),
    m_rows(std::make_shared<Rows>())
{
    m_tree.setFavourites(m_settings.favourites);
    m_tree.setRecent(m_settings.recent);
    for (const std::vector<fs::path> & folders : {m_settings.favourites, m_settings.recent})
        for (const fs::path & folder : folders)
            look({folder});
    refreshDrives();
}

Explorer::~Explorer()
{
    m_alive.reset();
}

const common::GallerySettings & Explorer::settings() const
{
    return m_settings;
}

bool Explorer::includesSubfolders(const fs::path & folder) const
{
    return m_settings.include_subfolders && !isDrive(folder);
}

WatchFolder Explorer::watch() const
{
    return m_watcher.function();
}

void Explorer::attach(Gallery & gallery, GalleryView & grid, Rml::ElementDocument & document)
{
    m_gallery = &gallery;
    m_grid = &grid;
    m_gallery->sort({m_settings.sort_by, m_settings.descending});
    m_gallery->group({m_settings.group_bursts, std::chrono::seconds(m_settings.burst_pause)});
    m_grid->setCellWidth(m_settings.thumbnail_size);
    createView(document);
}

void Explorer::moveTo(Rml::ElementDocument & document)
{
    const float position = m_view->scrollPosition();
    createView(document);
    m_view->scrollTo(position);
}

void Explorer::createView(Rml::ElementDocument & document)
{
    m_view = std::make_unique<FolderView>(document, m_texts, FolderView::Events{
        .show = [this](int row) { show(row); },
        .toggle = [this](int row) {
            m_tree.setCursor(row);
            m_tree.toggle(row);
        },
        .toggle_favourite = [this](int row) { m_tree.toggleFavourite(fs::path(m_tree.rows()[size_t(row)].path)); },
        .resize = [this](float width) { m_settings.folders_width = width; }});
}

void Explorer::show(int row)
{
    const FolderRow folder = m_tree.rows()[size_t(row)];
    if (folder.kind == FolderRow::Kind::Title)
        return;
    if (m_is_for_touch && folder.is_shown && !m_gallery->showsAll())
        return toggle();
    m_tree.setCursor(row);
    m_by_shortcut = folder.kind != FolderRow::Kind::Folder;
    m_callbacks.show(folder.path);
    m_by_shortcut &= m_gallery->listNumber() != m_list;
    m_callbacks.on_change();
}

void Explorer::useTouch(bool is_for_touch)
{
    m_is_drawer_open = m_is_info_open = false;
    m_is_for_touch = is_for_touch;
}

void Explorer::toggle()
{
    bool & is_shown = m_is_for_touch ? m_is_drawer_open : m_settings.folders_shown;
    is_shown = !is_shown;
    if (is_shown)
        m_view->focus();
    else
        m_view->leave();
    m_callbacks.on_change();
}

void Explorer::toggleInfo()
{
    bool & is_shown = m_is_for_touch ? m_is_info_open : m_settings.info_shown;
    is_shown = !is_shown;
    m_callbacks.on_change();
}

void Explorer::toggleFilmstrip()
{
    m_settings.filmstrip_shown = !m_settings.filmstrip_shown;
    m_callbacks.on_change();
}

void Explorer::setFilmstripHeight(bool is_upright, float height)
{
    (is_upright ? m_settings.filmstrip_height_upright : m_settings.filmstrip_height) = height;
}

void Explorer::toggleNextAfterMark()
{
    bool & goes_on = m_is_for_touch ? m_settings.touch_next_after_mark : m_settings.next_after_mark;
    goes_on = !goes_on;
    m_callbacks.on_change();
}

void Explorer::toggleSubfolders()
{
    if (isDriveShown())
        return m_callbacks.tell(simple("folders.not_for_drive"));
    m_settings.include_subfolders = !m_settings.include_subfolders;
    m_gallery->includeSubfolders(m_settings.include_subfolders);
    m_callbacks.on_change();
}

bool Explorer::isDriveShown() const
{
    return m_gallery->folder() && isDrive(*m_gallery->folder());
}

void Explorer::openParent()
{
    if (!canOpenParent())
        return;
    std::error_code error;
    const fs::path folder = tidyPath(fs::absolute(*m_gallery->folder(), error));
    m_callbacks.show(folder.parent_path());
    m_gallery->visitFolder(folder);
}

bool Explorer::canOpenParent() const
{
    return m_gallery->folder() && !m_gallery->showsAll() && !isDriveShown() &&
        std::ranges::none_of(m_drives, [&](const Drive & drive) { return drive.is_picked && isSamePath(drive.path, *m_gallery->folder()); });
}

void Explorer::load(const fs::path & folder)
{
    const fs::path watched_folder = system::WATCHES_DRIVES ? driveOf(folder) : folder;
    const bool is_watched = m_watches.contains(watched_folder);
    if (!is_watched)
        m_watches[watched_folder] = nullptr;
    m_threads.run(folder, [this, post = m_post, folder, watched_folder, is_watched, watch = watch(), rows = m_rows,
        files = m_workspace.services().disk] {
        const auto on_change = [this, post, rows](const FolderChanges & changes) {
            FolderChanges seen{.lost_track = changes.lost_track};
            {
                const std::lock_guard lock(rows->mutex);
                for (const fs::path & changed : changes.folders)
                    if (const fs::path around = changed.parent_path(); rows->folders.contains(around.native()) &&
                        !std::ranges::contains(seen.folders, around))
                        seen.folders.push_back(around);
            }
            if (seen.lost_track || !seen.folders.empty())
                post([this, seen] { takeChanges(seen); });
        };
        if (watch && !is_watched)
            post([this, watched_folder,
                watched = watch(watched_folder, {.with_subfolders = system::WATCHES_DRIVES}, on_change)] {
                if (watched)
                    m_watches[watched_folder] = watched;
                else
                    m_watches.erase(watched_folder);
            });
        post([this, folder, names = system::folderNames(*files, folder)] {
            const uint64_t number = m_tree.number();
            m_tree.setFolders(folder, names);
            look(m_tree.unknownIn(folder));
            if (m_tree.number() != number)
                m_callbacks.on_folders();
        });
    });
}

void Explorer::look(std::vector<fs::path> folders)
{
    if (folders.empty())
        return;
    const fs::path first = folders.front();
    m_threads.run(first, [this, post = m_post, folders = std::move(folders), files = m_workspace.services().disk] {
        const core::Time end = std::chrono::steady_clock::now() + LONGEST_LOOK;
        std::vector<std::pair<fs::path, FolderContent>> contents;
        do
        {
            const fs::path & folder = folders[contents.size()];
            contents.push_back({folder, system::contentOf(*files, folder)});
        }
        while (contents.size() < folders.size() && std::chrono::steady_clock::now() < end);
        post([this, contents, rest = std::vector(folders.begin() + std::ptrdiff_t(contents.size()), folders.end())] {
            const uint64_t number = m_tree.number();
            m_tree.setContents(contents);
            look(rest);
            if (m_tree.number() != number)
                m_callbacks.on_folders();
        });
    });
}

void Explorer::takeChanges(const FolderChanges & changes)
{
    std::vector<fs::path> shortcuts;
    for (const FolderRow & row : m_tree.rows())
        if ((row.kind == FolderRow::Kind::Favourite || row.kind == FolderRow::Kind::Recent) &&
            std::ranges::contains(changes.folders, row.path.parent_path()))
            shortcuts.push_back(row.path);
    look(std::move(shortcuts));
    const std::vector<fs::path> open = m_tree.openFolders();
    if (changes.lost_track)
    {
        if (!system::WATCHES_DRIVES)
            m_watches.clear();
        for (const fs::path & folder : open)
            m_tree.reload(folder);
    }
    else
        for (const fs::path & folder : changes.folders)
        {
            if (std::ranges::contains(open, folder))
                m_tree.reload(folder);
            else
                look({folder});
        }
}

void Explorer::refreshDrives()
{
    m_threads.run({}, [this, post = m_post] {
        post([this, drives = system::drives()] { takeDrives(drives); });
    });
}

void Explorer::takeDrives(const std::vector<system::Drive> & drives)
{
    std::vector<Drive> known = std::exchange(m_drives, {});
    for (const system::Drive & drive : drives)
    {
        const auto old = std::ranges::find(known, drive.path, &system::Drive::path);
        const bool is_new = old == known.end();
        m_drives.push_back(is_new ? Drive{drive, std::nullopt} : std::move(*old));
        if (is_new || drive.can_be_empty || drive.is_picked)
            m_threads.run(drive.path, [this, post = m_post, drive] {
                post([this, path = drive.path, label = system::driveLabel(drive)] { takeLabel(path, label); });
            });
    }
    std::erase_if(m_watches, [&](const auto & watch) {
        return std::ranges::contains(known, watch.first, &system::Drive::path) &&
            !std::ranges::contains(m_drives, watch.first, &system::Drive::path);
    });
    showDrives();
}

void Explorer::takeLabel(const fs::path & path, const std::optional<std::string> & label)
{
    const auto drive = std::ranges::find(m_drives, path, &system::Drive::path);
    if (drive == m_drives.end())
        return;
    const bool was_known = drive->is_ready.has_value();
    const bool is_back = label && was_known && !*drive->is_ready;
    const bool is_changed = drive->is_ready != label.has_value() || (label && drive->label != *label);
    drive->is_ready = label.has_value();
    if (label)
        drive->label = *label;
    if (!is_changed)
        return;
    showDrives();
    if (!label)
    {
        m_watches.erase(path);
        m_tree.setContents({{path, FolderContent::Unreadable}});
    }
    else if (is_back)
        m_tree.setContents({{path, FolderContent::Unknown}});
    if (was_known)
        m_tree.reload(path);
    m_callbacks.on_folders();
}

void Explorer::showDrives()
{
    std::vector<FolderPlace> places;
    for (const Drive & drive : m_drives)
        if (!drive.can_be_empty || drive.is_ready.value_or(false))
            places.push_back({drive.path, drive.label});
    if (m_folder.has_root_path() && !m_drives.empty() && std::ranges::none_of(m_drives, [&](const Drive & drive) {
        return isInside(m_folder, drive.path);
    }))
        places.push_back({driveOf(m_folder), core::toUtf8(driveOf(m_folder))});
    if (places == m_places)
        return;
    m_places = std::move(places);
    m_tree.setPlaces(m_places);
    m_callbacks.on_folders();
}

void Explorer::addActions(Actions & actions)
{
    actions.add("toggle_folders", {.run = [this] { toggle(); }, .is_on = [this] { return isShown(); }});
    actions.add("toggle_subfolders", {.run = [this] { toggleSubfolders(); },
        .is_on = [this] { return m_settings.include_subfolders && !isDriveShown(); },
        .is_enabled = [this] { return !isDriveShown(); }});
    actions.add("open_parent", {.run = [this] { openParent(); }, .is_enabled = [this] { return canOpenParent(); }});
    actions.add("show_inside", {.run = [this] {
            if (!m_gallery->showsAll())
                m_gallery->includeSubfolders(!m_gallery->hasSubfolders(), true);
        },
        .is_on = [this] { return m_gallery->hasSubfolders() && !m_gallery->showsAll(); },
        .is_enabled = [this] { return !m_gallery->showsAll(); }});
    actions.add("stop_reading", {[this] { m_gallery->stopReading(); }});
    actions.add("read_again", {.run = [this] {
            m_gallery->readAgain();
            takeChanges({.lost_track = true});
        },
        .is_enabled = [this] { return m_gallery->folder() && !m_gallery->showsAll(); }});
    actions.add("next_after_mark", {.run = [this] { toggleNextAfterMark(); }, .is_on = [this] { return goesOnAfterMark(); }});
    actions.add("toggle_filmstrip", {.run = [this] { toggleFilmstrip(); }, .is_on = [this] { return m_settings.filmstrip_shown; }});
    actions.add("toggle_info", {.run = [this] { toggleInfo(); }, .is_on = [this] { return isInfoShown(); }});

    const auto go = [this](GridMove direction) {
        return Actions::Behaviour{[this, direction] {
            if (!move(direction))
                m_grid->move(*m_gallery, direction);
        }};
    };
    actions.add("go_left", go(GridMove::Left));
    actions.add("go_right", go(GridMove::Right));
    actions.add("go_up", go(GridMove::Up));
    actions.add("go_down", go(GridMove::Down));
    actions.add("go_page_up", go(GridMove::PageUp));
    actions.add("go_page_down", go(GridMove::PageDown));
    actions.add("go_first", go(GridMove::First));
    actions.add("go_last", go(GridMove::Last));
    const auto select = [this](GridMove direction) {
        return Actions::Behaviour{[this, direction] { m_grid->move(*m_gallery, direction, true); }};
    };
    actions.add("select_left", select(GridMove::Left));
    actions.add("select_right", select(GridMove::Right));
    actions.add("select_up", select(GridMove::Up));
    actions.add("select_down", select(GridMove::Down));
    actions.add("select_page_up", select(GridMove::PageUp));
    actions.add("select_page_down", select(GridMove::PageDown));
    actions.add("select_first", select(GridMove::First));
    actions.add("select_last", select(GridMove::Last));
    actions.add("select_all", {[this] { m_gallery->selectAll(); }});
    actions.add("clear_selection", {[this] { m_gallery->select(m_gallery->current()); }});
}

bool Explorer::hasKeyboard() const
{
    return m_view->hasFocus() && isShown();
}

bool Explorer::move(GridMove direction)
{
    if (!hasKeyboard())
        return false;
    m_tree.move(direction, m_view->rowsOnPage());
    return true;
}

bool Explorer::openRow()
{
    if (!hasKeyboard())
        return false;
    if (m_tree.cursor() >= 0)
        show(m_tree.cursor());
    return true;
}

bool Explorer::leave()
{
    if (!hasKeyboard())
        return false;
    m_view->leave();
    return true;
}

void Explorer::noteFolder()
{
    if (m_gallery->listNumber() != m_list && m_gallery->folder())
    {
        std::error_code error;
        m_folder = tidyPath(fs::absolute(*m_gallery->folder(), error));
        m_list = m_gallery->listNumber();
        m_is_noted = false;
        showDrives();
        m_tree.show(m_folder, !std::exchange(m_by_shortcut, false));
        m_callbacks.on_change();
    }
    if (m_is_noted || m_gallery->isFailed() || (m_gallery->isListing() && m_gallery->count() == 0))
        return;
    m_is_noted = true;
    m_settings.last_folder = m_folder;
    std::erase_if(m_settings.recent, [&](const fs::path & other) { return isSamePath(other, m_folder); });
    m_settings.recent.insert(m_settings.recent.begin(), m_folder);
    m_settings.recent.resize(std::min(m_settings.recent.size(), MOST_RECENT));
    m_tree.setRecent(m_settings.recent);
    look({m_folder});
    m_callbacks.on_change();
}

void Explorer::update()
{
    noteFolder();
    m_settings.favourites = m_tree.favourites();
    m_settings.thumbnail_size = m_grid->cellWidth();
    m_settings.sort_by = m_gallery->sorting().by;
    m_settings.descending = m_gallery->sorting().descending;
    m_settings.group_bursts = m_gallery->grouping().is_on;
    m_settings.burst_pause = int(m_gallery->grouping().longest_pause.count());
    if (std::exchange(m_rows_number, m_tree.number()) != m_tree.number())
    {
        std::unordered_set<fs::path::string_type> folders;
        for (const FolderRow & row : m_tree.rows())
            if (row.kind == FolderRow::Kind::Folder)
                folders.insert(row.path.native());
            else if (row.kind != FolderRow::Kind::Title)
                folders.insert(row.path.parent_path().native());
        const std::lock_guard lock(m_rows->mutex);
        m_rows->folders = std::move(folders);
    }

    const core::Time now = std::chrono::steady_clock::now();
    if (m_noted != m_settings)
    {
        m_noted = m_settings;
        m_save_at = now + SAVE_DELAY;
    }
    if (m_save_at && *m_save_at <= now)
    {
        m_save_at.reset();
        m_store.changeLater([gallery = m_settings](common::Settings & settings) { settings.gallery = gallery; },
            [this](std::function<void()> write) { m_workspace.services().workers->run(core::WorkKind::Save, std::move(write)); });
    }
}

std::optional<core::Time> Explorer::nextDeadline() const
{
    return m_save_at;
}

void Explorer::save()
{
    update();
    if (std::exchange(m_save_at, std::nullopt))
        m_store.change([gallery = m_settings](common::Settings & settings) { settings.gallery = gallery; });
}

void Explorer::prepare()
{
    m_view->setWidth(m_settings.folders_width);
}

bool Explorer::sync()
{
    return isShown() && m_view->sync(m_tree);
}

void Explorer::goTo(const fs::path & folder)
{
    (m_is_for_touch ? m_is_drawer_open : m_settings.folders_shown) = true;
    m_tree.goToFolder(folder);
    m_view->focus();
}

void Explorer::forget(const fs::path & folder)
{
    std::vector<fs::path> favourites = m_tree.favourites();
    const auto is_deleted = [&](const fs::path & other) { return isSamePath(other, folder); };
    if (std::erase_if(favourites, is_deleted) > 0)
        m_tree.setFavourites(favourites);
    if (std::erase_if(m_settings.recent, is_deleted) > 0)
        m_tree.setRecent(m_settings.recent);
    m_tree.reload(folder.parent_path());
}

FolderTree & Explorer::tree()
{
    return m_tree;
}

FolderView & Explorer::view()
{
    return *m_view;
}
}
