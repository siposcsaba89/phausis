#include "app/explorer.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <core/file_system.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr size_t MOST_RECENT = 5;
constexpr std::chrono::milliseconds SAVE_DELAY{1000};
constexpr std::chrono::milliseconds LONGEST_LOOK{100}; /// then other work for the drive can come between

/// The drive, or the shared folder on another computer.
fs::path driveOf(const fs::path & folder)
{
#ifdef _WIN32
    if (folder.root_name().native().starts_with(L"\\\\") && folder.has_relative_path())
        return folder.root_path() / *folder.relative_path().begin();
#endif
    return folder.root_path();
}
}

/// The newest settings, so it does not matter which writer comes last.
struct Explorer::SavedSettings
{
    fs::path file;
    std::mutex mutex;
    common::GallerySettings settings;
    std::mutex writing;
};

/// The folders with a row, and those around the favourites and the last folders. The thread of the watcher asks, so that changes elsewhere wake nobody.
struct Explorer::Rows
{
    std::mutex mutex;
    std::unordered_set<fs::path::string_type> folders;
};

Explorer::Explorer(core::Workspace & workspace, fs::path settings_file, const Texts & texts, Callbacks callbacks) :
    m_workspace(workspace),
    m_texts(texts),
    m_callbacks(std::move(callbacks)),
    m_post(workspace.onMainThread<std::function<void()>>([alive = std::weak_ptr(m_alive)](const auto & function) {
        if (alive.lock())
            function();
    })),
    m_saved(std::make_shared<SavedSettings>()),
    m_tree([this](const fs::path & folder) { load(folder); }),
    m_rows(std::make_shared<Rows>())
{
    core::DiskFileSystem disk;
    m_saved->file = std::move(settings_file);
    if (const auto settings = common::readSettings(disk, m_saved->file))
        m_settings = settings->gallery;
    else
        std::fprintf(stderr, "%s\n", settings.error().message.c_str());
    m_saved->settings = m_settings;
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

WatchFolder Explorer::watch() const
{
    return m_watcher.function();
}

void Explorer::attach(Gallery & gallery, GalleryView & grid, Rml::ElementDocument & document)
{
    m_gallery = &gallery;
    m_grid = &grid;
    m_gallery->sort({m_settings.sort_by, m_settings.descending});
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
    m_tree.setCursor(row);
    m_by_shortcut = folder.kind != FolderRow::Kind::Folder;
    m_callbacks.show(folder.path);
    m_by_shortcut &= m_gallery->listNumber() != m_list;
    m_callbacks.on_change();
}

void Explorer::toggle()
{
    m_settings.folders_shown = !m_settings.folders_shown;
    if (m_settings.folders_shown)
        m_view->focus();
    else
        m_view->leave();
    m_callbacks.on_change();
}

void Explorer::toggleInfo()
{
    m_settings.info_shown = !m_settings.info_shown;
    m_callbacks.on_change();
}

void Explorer::toggleSubfolders()
{
    m_settings.with_subfolders = !m_settings.with_subfolders;
    m_gallery->includeSubfolders(m_settings.with_subfolders);
    m_callbacks.on_change();
}

void Explorer::load(const fs::path & folder)
{
    const fs::path drive = driveOf(folder);
    const bool is_watched = m_watches.contains(drive);
    if (!is_watched)
        m_watches[drive] = nullptr;
    m_threads.run(folder, [this, post = m_post, folder, drive, is_watched, watch = watch(), rows = m_rows] {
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
            post([this, drive, watched = watch(drive, {.with_subfolders = true}, on_change)] {
                if (watched)
                    m_watches[drive] = watched;
                else
                    m_watches.erase(drive);
            });
        post([this, folder, names = system::folderNames(folder)] {
            const uint64_t number = m_tree.number();
            m_tree.setFolders(folder, names);
            look(m_tree.unknownIn(folder));
            if (m_tree.number() != number)
                m_callbacks.on_change();
        });
    });
}

void Explorer::look(std::vector<fs::path> folders)
{
    if (folders.empty())
        return;
    const fs::path first = folders.front();
    m_threads.run(first, [this, post = m_post, folders = std::move(folders)] {
        const core::Time end = std::chrono::steady_clock::now() + LONGEST_LOOK;
        std::vector<std::pair<fs::path, FolderContent>> contents;
        do
        {
            const fs::path & folder = folders[contents.size()];
            contents.push_back({folder, system::contentOf(folder)});
        }
        while (contents.size() < folders.size() && std::chrono::steady_clock::now() < end);
        post([this, contents, rest = std::vector(folders.begin() + std::ptrdiff_t(contents.size()), folders.end())] {
            const uint64_t number = m_tree.number();
            m_tree.setContents(contents);
            look(rest);
            if (m_tree.number() != number)
                m_callbacks.on_change();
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
        for (const fs::path & folder : open)
            m_tree.reload(folder);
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
        if (is_new || drive.can_be_empty)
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
    if (was_known)
        m_tree.reload(path);
    m_callbacks.on_change();
}

void Explorer::showDrives()
{
    std::vector<FolderPlace> places;
    for (const Drive & drive : m_drives)
        if (!drive.can_be_empty || drive.is_ready.value_or(false))
            places.push_back({drive.path, drive.label});
    const fs::path root = m_folder.root_path();
    if (!root.empty() && !m_drives.empty() && std::ranges::none_of(m_drives, [&](const Drive & drive) {
        return isSamePath(drive.path, root);
    }))
        places.push_back({driveOf(m_folder), core::toUtf8(driveOf(m_folder))});
    if (places == m_places)
        return;
    m_places = std::move(places);
    m_tree.setPlaces(m_places);
    m_callbacks.on_change();
}

bool Explorer::run(KeyCommand command)
{
    if (!m_view->hasFocus() || !m_settings.folders_shown)
        return false;
    const auto move = [this](GridMove direction) {
        m_tree.move(direction, m_view->rowsOnPage());
        return true;
    };
    switch (command)
    {
    case KeyCommand::Left: return move(GridMove::Left);
    case KeyCommand::Right: return move(GridMove::Right);
    case KeyCommand::Up: return move(GridMove::Up);
    case KeyCommand::Down: return move(GridMove::Down);
    case KeyCommand::PageUp: return move(GridMove::PageUp);
    case KeyCommand::PageDown: return move(GridMove::PageDown);
    case KeyCommand::First: return move(GridMove::First);
    case KeyCommand::Last: return move(GridMove::Last);
    case KeyCommand::Enter:
        if (m_tree.cursor() >= 0)
            show(m_tree.cursor());
        return true;
    case KeyCommand::Cancel: m_view->leave(); return true;
    default: return false;
    }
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
    {
        const std::lock_guard lock(m_saved->mutex);
        if (m_saved->settings != m_settings)
        {
            m_saved->settings = m_settings;
            m_save_at = now + SAVE_DELAY;
        }
    }
    if (m_save_at && *m_save_at <= now)
    {
        m_save_at.reset();
        m_workspace.services().workers->run(core::WorkKind::Save, writeSettings());
    }
}

std::function<void()> Explorer::writeSettings() const
{
    return [saved = m_saved] {
        core::DiskFileSystem disk;
        const std::lock_guard lock(saved->writing);
        const auto written = common::changeSettings(disk, saved->file, [&](common::Settings & settings) {
            const std::lock_guard lock_settings(saved->mutex);
            settings.gallery = saved->settings;
            return model::Result<void>();
        });
        if (!written)
            std::fprintf(stderr, "%s\n", written.error().message.c_str());
    };
}

std::optional<core::Time> Explorer::nextDeadline() const
{
    return m_save_at;
}

void Explorer::save()
{
    update();
    if (std::exchange(m_save_at, std::nullopt))
        writeSettings()();
}

void Explorer::prepare()
{
    m_view->setWidth(m_settings.folders_width);
}

bool Explorer::sync()
{
    return m_settings.folders_shown && m_view->sync(m_tree);
}

void Explorer::goTo(const fs::path & folder)
{
    m_settings.folders_shown = true;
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
