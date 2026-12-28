#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <model/error.h>
#include "logic/grid.h"

namespace desktop
{
/// Without "..", with the separators of the system and none at the end.
std::filesystem::path tidyPath(const std::filesystem::path & path);
/// On Windows, capital letters do not matter.
bool isSamePath(const std::filesystem::path & a, const std::filesystem::path & b);
/// Also true for the folder itself.
bool isInside(const std::filesystem::path & path, const std::filesystem::path & folder);
/// The drive, or the shared folder on another computer.
std::filesystem::path driveOf(const std::filesystem::path & folder);
bool isDrive(const std::filesystem::path & folder);
/// The name of the folder, or the whole path of a drive.
std::string folderLabel(const std::filesystem::path & folder);

/// A drive, or another folder the tree starts from.
struct FolderPlace
{
    std::filesystem::path path;
    std::string label;

    bool operator==(const FolderPlace &) const = default;
};

enum class FolderContent
{
    Unknown,
    HasFolders,
    NoFolders,
    Unreadable
};

struct FolderRow
{
    enum class Kind
    {
        Title,
        Favourite,
        Recent,
        Folder
    };

    Kind kind = Kind::Folder;
    std::filesystem::path path;
    std::string label; /// of a title the key of its text
    int depth = 0;
    bool can_open = false;
    bool is_open = false;
    bool is_loading = false;
    bool is_unreadable = false;
    bool is_shown = false; /// in the gallery
    bool is_favourite = false;

    bool operator==(const FolderRow &) const = default;
};

/// The rows of the folder panel: favourites, the last folders, and the tree of all drives. It reads nothing from the disk
/// but asks for the content of a folder when it is opened. Folders with the same path are in the same state.
class FolderTree
{
public:
    /// The function must lead to setFolders(), later.
    explicit FolderTree(std::function<void(const std::filesystem::path &)> load);
    ~FolderTree();

    void setPlaces(const std::vector<FolderPlace> & places);
    void setFavourites(std::vector<std::filesystem::path> folders);
    void setRecent(std::vector<std::filesystem::path> folders);
    const std::vector<std::filesystem::path> & favourites() const;
    void toggleFavourite(const std::filesystem::path & folder);

    /// The names of the folders in a folder. What was open stays open.
    void setFolders(const std::filesystem::path & folder,
        const model::Result<std::vector<std::filesystem::path>> & names);
    void setContents(const std::vector<std::pair<std::filesystem::path, FolderContent>> & contents);
    /// Folders inside of which nothing is known yet.
    std::vector<std::filesystem::path> unknownIn(const std::filesystem::path & folder) const;
    /// Asks for the content again when the folder is open.
    void reload(const std::filesystem::path & folder);
    std::vector<std::filesystem::path> openFolders() const;

    /// Marks the folder of the gallery and opens the way to it, as soon as its folders are loaded. Its row should become
    /// visible unless the user has just used another row for the same folder.
    void show(const std::filesystem::path & folder, bool go_there = true);

    /// Closes all folders except the way to the one in the gallery.
    void collapse();
    /// Reads the folder around it again, opens the way and moves the cursor there. For a folder that is new on the disk.
    void goToFolder(const std::filesystem::path & folder);

    const std::vector<FolderRow> & rows() const;
    /// Grows with every change of the rows.
    uint64_t number() const;
    /// The row for the keyboard, or -1.
    int cursor() const;
    void setCursor(int row);
    void toggle(int row);
    /// Right opens a folder or goes into it, left closes it or goes to the one around it.
    void move(GridMove direction, int page_rows);
    /// A row that should become visible.
    std::optional<int> takeRowToSee();
private:
    struct Node;
    struct Cursor
    {
        FolderRow::Kind kind = FolderRow::Kind::Folder;
        std::filesystem::path path;
    };

    std::vector<Node *> find(const std::filesystem::path & folder) const;
    void open(Node & node);
    void load(Node & node);
    void followWay();
    void addRows(const Node & node, int depth);
    void addShortcuts(const char * title, FolderRow::Kind kind, const std::vector<std::filesystem::path> & folders);
    void rebuild();
    void goTo(int row);
    bool isFavourite(const std::filesystem::path & folder) const;

    std::function<void(const std::filesystem::path &)> m_load;
    std::vector<std::unique_ptr<Node>> m_places;
    std::vector<std::filesystem::path> m_favourites;
    std::vector<std::filesystem::path> m_recent;
    std::vector<std::filesystem::path> m_unreadable; /// favourites and last folders
    std::filesystem::path m_shown;
    std::optional<std::filesystem::path> m_way;
    std::filesystem::path m_read_again; /// had no folders before, but the way leads through it
    bool m_go_there = true;

    std::vector<FolderRow> m_rows;
    uint64_t m_number = 0;
    std::optional<Cursor> m_cursor;
    int m_cursor_row = -1;
    std::optional<int> m_row_to_see;
};
}
