#include "logic/folder_tree.h"

#include <algorithm>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <SDL3/SDL_stdinc.h>
#include <core/file_system.h>
#include "logic/photo_order.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
bool isSameName(const fs::path & a, const fs::path & b)
{
#ifdef _WIN32
    return a == b || (a.native().size() == b.native().size() &&
        SDL_strcasecmp(core::toUtf8(a).c_str(), core::toUtf8(b).c_str()) == 0);
#else
    return a == b;
#endif
}

/// The names that lead from the first folder to the second, or nothing when it is not inside.
std::optional<std::vector<fs::path>> wayBetween(const fs::path & from, const fs::path & to)
{
    const auto [end, rest] = std::mismatch(from.begin(), from.end(), to.begin(), to.end(), isSameName);
    if (end != from.end())
        return std::nullopt;
    return std::vector<fs::path>(rest, to.end());
}

bool contains(const std::vector<fs::path> & folders, const fs::path & folder)
{
    return std::ranges::any_of(folders, [&](const fs::path & other) { return isSamePath(other, folder); });
}
}

fs::path tidyPath(const fs::path & path)
{
    fs::path result = path.lexically_normal().make_preferred();
    return result.has_filename() || !result.has_relative_path() ? result : result.parent_path();
}

bool isSamePath(const fs::path & a, const fs::path & b)
{
    return isSameName(tidyPath(a), tidyPath(b));
}

bool isInside(const fs::path & path, const fs::path & folder)
{
    return wayBetween(tidyPath(folder), tidyPath(path)).has_value();
}

fs::path driveOf(const fs::path & folder)
{
#ifdef _WIN32
    if (folder.root_name().native().starts_with(L"\\\\") && folder.has_relative_path())
        return folder.root_path() / *folder.relative_path().begin();
#endif
    return folder.root_path();
}

bool isDrive(const fs::path & folder)
{
    return isSamePath(folder, driveOf(folder));
}

std::string folderLabel(const fs::path & folder)
{
    return core::toUtf8(folder.has_filename() ? folder.filename() : folder);
}

struct FolderTree::Node
{
    fs::path path;
    std::string label;
    std::string sort_name;
    FolderContent content = FolderContent::Unknown;
    bool is_open = false;
    int answers_to_come = 0;
    bool was_loaded = false;
    std::vector<std::unique_ptr<Node>> folders;
    std::unordered_map<fs::path::string_type, Node *> by_name;

    explicit Node(fs::path folder) :
        path(std::move(folder)), label(folderLabel(path)), sort_name(sortName(label))
    {
    }
    Node * find(const fs::path & name) const
    {
        if (const auto exact = by_name.find(name.native()); exact != by_name.end())
            return exact->second;
        const auto found = std::ranges::find_if(folders, [&](const auto & folder) {
            return isSameName(folder->path.filename(), name);
        });
        return found == folders.end() ? nullptr : found->get();
    }
};

FolderTree::FolderTree(std::function<void(const fs::path &)> load) :
    m_load(std::move(load))
{
}

FolderTree::~FolderTree() = default;

void FolderTree::setPlaces(const std::vector<FolderPlace> & places)
{
    std::vector<std::unique_ptr<Node>> nodes;
    for (const FolderPlace & place : places)
    {
        const auto known = std::ranges::find_if(m_places, [&](const auto & node) {
            return node && isSamePath(node->path, place.path);
        });
        nodes.push_back(known == m_places.end() ? std::make_unique<Node>(place.path) : std::move(*known));
        nodes.back()->label = place.label;
    }
    m_places = std::move(nodes);
    followWay();
    rebuild();
}

void FolderTree::setFavourites(std::vector<fs::path> folders)
{
    m_favourites = std::move(folders);
    std::ranges::transform(m_favourites, m_favourites.begin(), tidyPath);
    rebuild();
}

void FolderTree::setRecent(std::vector<fs::path> folders)
{
    m_recent = std::move(folders);
    rebuild();
}

const std::vector<fs::path> & FolderTree::favourites() const
{
    return m_favourites;
}

void FolderTree::toggleFavourite(const fs::path & folder)
{
    if (std::erase_if(m_favourites, [&](const fs::path & other) { return isSamePath(other, folder); }) == 0)
        m_favourites.push_back(tidyPath(folder));
    rebuild();
}

bool FolderTree::isFavourite(const fs::path & folder) const
{
    return std::ranges::any_of(m_favourites, [&](const fs::path & other) { return isSameName(other, folder); });
}

std::vector<FolderTree::Node *> FolderTree::find(const fs::path & folder) const
{
    std::vector<Node *> found;
    for (const auto & place : m_places)
    {
        const auto way = wayBetween(place->path, tidyPath(folder));
        Node * node = way ? place.get() : nullptr;
        for (size_t i = 0; node && i < way->size(); ++i)
            node = node->find((*way)[i]);
        if (node)
            found.push_back(node);
    }
    return found;
}

void FolderTree::load(Node & node)
{
    ++node.answers_to_come;
    m_load(node.path);
}

void FolderTree::open(Node & node)
{
    node.is_open = true;
    load(node);
}

void FolderTree::setFolders(const fs::path & folder, const model::Result<std::vector<fs::path>> & names)
{
    const std::vector<Node *> nodes = find(folder);
    for (Node * node : nodes)
        node->answers_to_come = std::max(node->answers_to_come - 1, 0);
    if (std::ranges::any_of(nodes, [](const Node * node) { return node->answers_to_come > 0; }))
        return;
    for (Node * node : nodes)
    {
        node->was_loaded = true;
        if (!names)
        {
            node->content = FolderContent::Unreadable;
            node->is_open = false;
            node->folders.clear();
            node->by_name.clear();
            continue;
        }
        std::vector<std::unique_ptr<Node>> folders;
        std::unordered_map<fs::path::string_type, std::unique_ptr<Node>> known;
        for (std::unique_ptr<Node> & old : node->folders)
            known[old->path.filename().native()] = std::move(old);
        node->by_name.clear();
        for (const fs::path & name : *names)
        {
            std::unique_ptr<Node> & old = known[name.native()];
            folders.push_back(old ? std::move(old) : std::make_unique<Node>(node->path / name));
            node->by_name[name.native()] = folders.back().get();
        }
        std::ranges::sort(folders, {}, [](const auto & other) { return std::tie(other->sort_name, other->path); });
        node->folders = std::move(folders);
        node->content = node->folders.empty() ? FolderContent::NoFolders : FolderContent::HasFolders;
        node->is_open &= !node->folders.empty();
    }
    followWay();
    rebuild();
}

void FolderTree::setContents(const std::vector<std::pair<fs::path, FolderContent>> & contents)
{
    for (const auto & [folder, content] : contents)
    {
        for (Node * node : find(folder))
            if (!node->is_open)
                node->content = content;
        if (contains(m_favourites, folder) || contains(m_recent, folder))
        {
            std::erase_if(m_unreadable, [&](const fs::path & other) { return isSamePath(other, folder); });
            if (content == FolderContent::Unreadable)
                m_unreadable.push_back(folder);
        }
    }
    rebuild();
}

std::vector<fs::path> FolderTree::unknownIn(const fs::path & folder) const
{
    std::vector<fs::path> unknown;
    if (const auto found = find(folder); !found.empty())
        for (const auto & node : found.front()->folders)
            if (node->content == FolderContent::Unknown)
                unknown.push_back(node->path);
    return unknown;
}

void FolderTree::reload(const fs::path & folder)
{
    for (Node * node : find(folder))
        if (node->is_open)
            return load(*node);
}

std::vector<fs::path> FolderTree::openFolders() const
{
    std::vector<fs::path> open;
    for (const FolderRow & row : m_rows)
        if (row.is_open)
            open.push_back(row.path);
    return open;
}

void FolderTree::show(const fs::path & folder, bool go_there)
{
    m_shown = tidyPath(folder);
    m_way = m_shown;
    m_read_again.clear();
    m_go_there = go_there;
    followWay();
    rebuild();
}

void FolderTree::collapse()
{
    const auto close = [this](const auto & self, Node & node) -> void {
        const auto way = wayBetween(node.path, m_shown);
        node.is_open &= way && !way->empty();
        for (const auto & folder : node.folders)
            self(self, *folder);
    };
    for (const auto & place : m_places)
        close(close, *place);
    rebuild();
    m_row_to_see = m_cursor_row;
}

void FolderTree::goToFolder(const fs::path & folder)
{
    m_way = tidyPath(folder);
    m_read_again.clear();
    m_go_there = true;
    bool is_asked = false;
    for (Node * node : find(m_way->parent_path()))
    {
        node->is_open = true;
        if (!std::exchange(is_asked, true))
            load(*node);
    }
    followWay();
    rebuild();
}

void FolderTree::followWay()
{
    if (!m_way)
        return;
    Node * node = nullptr;
    std::vector<fs::path> way;
    for (const auto & place : m_places)
        if (auto from_here = wayBetween(place->path, *m_way); from_here && (!node || from_here->size() < way.size()))
        {
            node = place.get();
            way = std::move(*from_here);
        }
    if (!node)
        return;
    for (const fs::path & name : way)
    {
        const bool was_empty = node->was_loaded && node->folders.empty();
        if (!node->is_open && (!was_empty || m_read_again != node->path))
        {
            if (was_empty)
                m_read_again = node->path;
            open(*node);
        }
        Node * next = node->find(name);
        if (!next && node->answers_to_come > 0)
            return;
        if (!next)
        {
            m_way.reset();
            return;
        }
        node = next;
    }
    m_way.reset();
    if (!m_go_there)
        return;
    m_cursor = {FolderRow::Kind::Folder, node->path};
    m_row_to_see = -1;
}

void FolderTree::addShortcuts(const char * title, FolderRow::Kind kind, const std::vector<fs::path> & folders)
{
    const size_t start = m_rows.size();
    for (const fs::path & folder : folders)
        if (kind == FolderRow::Kind::Favourite || !isFavourite(folder))
            m_rows.push_back({.kind = kind,
                .path = folder,
                .label = folderLabel(folder),
                .is_unreadable = contains(m_unreadable, folder),
                .is_shown = isSamePath(folder, m_shown),
                .is_favourite = kind == FolderRow::Kind::Favourite});
    if (m_rows.size() > start)
        m_rows.insert(m_rows.begin() + std::ptrdiff_t(start), {.kind = FolderRow::Kind::Title, .label = title});
}

void FolderTree::addRows(const Node & node, int depth)
{
    m_rows.push_back({.kind = FolderRow::Kind::Folder,
        .path = node.path,
        .label = node.label,
        .depth = depth,
        .can_open = node.content == FolderContent::HasFolders || node.content == FolderContent::Unknown,
        .is_open = node.is_open,
        .is_loading = node.answers_to_come > 0 && !node.was_loaded,
        .is_unreadable = node.content == FolderContent::Unreadable});
    if (node.is_open)
        for (const auto & folder : node.folders)
            addRows(*folder, depth + 1);
}

void FolderTree::rebuild()
{
    const std::vector<FolderRow> rows_before = std::exchange(m_rows, {});
    const int cursor_before = m_cursor_row;
    const uint64_t number_before = m_number;
    addShortcuts("folders.favourites", FolderRow::Kind::Favourite, m_favourites);
    addShortcuts("folders.recent", FolderRow::Kind::Recent, m_recent);
    if (!m_places.empty())
        m_rows.push_back({.kind = FolderRow::Kind::Title, .label = "folders.computer"});
    const size_t first = m_rows.size();
    for (const auto & place : m_places)
        addRows(*place, 0);
    for (size_t i = first; i < m_rows.size(); ++i)
    {
        m_rows[i].is_shown = isSameName(m_rows[i].path, m_shown);
        m_rows[i].is_favourite = isFavourite(m_rows[i].path);
    }

    const auto row_of = [&](const Cursor & cursor) {
        const auto row = std::ranges::find_if(m_rows, [&](const FolderRow & other) {
            return other.kind == cursor.kind && other.path == cursor.path;
        });
        return row == m_rows.end() ? -1 : int(row - m_rows.begin());
    };
    if (m_cursor)
    {
        int row = row_of(*m_cursor);
        while (row < 0 && m_cursor->kind == FolderRow::Kind::Folder && m_cursor->path.has_relative_path())
        {
            m_cursor->path = m_cursor->path.parent_path();
            row = row_of(*m_cursor);
        }
        if (row < 0 && !m_rows.empty())
            row = std::clamp(m_cursor_row, 1, int(m_rows.size()) - 1);
        if (row >= 0 && m_rows[size_t(row)].kind == FolderRow::Kind::Title)
            --row;
        setCursor(row);
    }
    if (m_row_to_see)
        m_row_to_see = m_cursor_row;
    const bool is_changed = m_rows != rows_before || m_cursor_row != cursor_before || m_row_to_see;
    m_number = is_changed ? number_before + 1 : number_before;
}

const std::vector<FolderRow> & FolderTree::rows() const
{
    return m_rows;
}

uint64_t FolderTree::number() const
{
    return m_number;
}

int FolderTree::cursor() const
{
    return m_cursor_row;
}

void FolderTree::setCursor(int row)
{
    m_cursor.reset();
    m_cursor_row = -1;
    if (row < 0 || row >= int(m_rows.size()) || m_rows[size_t(row)].kind == FolderRow::Kind::Title)
        return;
    m_cursor = {m_rows[size_t(row)].kind, m_rows[size_t(row)].path};
    m_cursor_row = row;
    ++m_number;
}

void FolderTree::goTo(int row)
{
    setCursor(row);
    if (m_cursor_row >= 0)
        m_row_to_see = m_cursor_row;
    ++m_number;
}

void FolderTree::toggle(int row)
{
    const FolderRow wanted = m_rows[size_t(row)];
    if (wanted.kind != FolderRow::Kind::Folder)
        return;
    if (wanted.is_open)
        m_way.reset();
    bool is_asked = false;
    for (Node * node : find(wanted.path))
    {
        node->is_open = !wanted.is_open;
        if (node->is_open && !std::exchange(is_asked, true))
            load(*node);
    }
    rebuild();
}

void FolderTree::move(GridMove direction, int page_rows)
{
    const int count = int(m_rows.size());
    const auto step = [&](int from, int by) {
        int row = from;
        while (row + by >= 0 && row + by < count)
        {
            row += by;
            if (m_rows[size_t(row)].kind != FolderRow::Kind::Title)
                return row;
        }
        return from;
    };
    const int row = m_cursor_row;
    if (row < 0 || direction == GridMove::First)
        return goTo(step(-1, 1));
    const FolderRow & current = m_rows[size_t(row)];
    switch (direction)
    {
    case GridMove::Up: return goTo(step(row, -1));
    case GridMove::Down: return goTo(step(row, 1));
    case GridMove::PageUp: return goTo(step(std::max(row - page_rows, 0) + 1, -1));
    case GridMove::PageDown: return goTo(step(std::min(row + page_rows, count - 1) - 1, 1));
    case GridMove::Last: return goTo(step(count, -1));
    case GridMove::Left:
        if (current.is_open)
            return toggle(row);
        if (current.depth > 0)
        {
            int around = row;
            while (m_rows[size_t(around)].depth >= current.depth)
                --around;
            goTo(around);
        }
        return;
    case GridMove::Right:
        if (!current.is_open)
            toggle(row);
        else if (row + 1 < count && m_rows[size_t(row + 1)].depth > current.depth)
            goTo(row + 1);
        return;
    case GridMove::First: return;
    }
}

std::optional<int> FolderTree::takeRowToSee()
{
    return std::exchange(m_row_to_see, std::nullopt);
}
}
