#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <model/error.h>
#include "logic/folder_tree.h"
#include "logic/photo_listing.h"

/// What the folder panel needs from the system. Everything except drives() can block for a long time.
namespace desktop::system
{
struct Drive
{
    std::filesystem::path path;
    std::string label; /// until driveLabel() has answered
    bool can_be_empty = false; /// such as a card reader
};

/// On Linux the home folder and the root, on Android the shared storage.
std::vector<Drive> drives();
/// Empty when there is nothing in the drive, or it is not connected.
std::optional<std::string> driveLabel(const Drive & drive);

model::Result<std::vector<std::filesystem::path>> folderNames(const std::filesystem::path & folder);
/// Of a folder that begins with very many files, only that there can be folders in it.
FolderContent contentOf(const std::filesystem::path & folder);

/// Linux needs a watch for each folder, too many for a whole drive.
#ifdef _WIN32
inline constexpr bool WATCHES_DRIVES = true;
#else
inline constexpr bool WATCHES_DRIVES = false;
#endif

/// Tells about changes on the disk without asking for them. Changes that come close together are told once, when it is
/// quiet for a moment or after two seconds. A drive that is removed is released in time.
class FolderWatcher
{
public:
    FolderWatcher();
    ~FolderWatcher();
    FolderWatcher(const FolderWatcher &) = delete;
    FolderWatcher & operator=(const FolderWatcher &) = delete;

    /// See WatchFolder. Can be called from any thread, also after the end of the watcher.
    WatchFolder function() const;
private:
    struct State;

    std::shared_ptr<State> m_state;
};
}
