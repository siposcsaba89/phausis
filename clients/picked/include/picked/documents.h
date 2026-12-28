#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <system_error>
#include <vector>

/// The documents of the folders that the user has picked in the dialog of Android, by their made-up paths:
/// /picked/primary/DCIM/Camera is the document "primary:DCIM/Camera". The other half is PickedFolders.java, and nothing here works
/// before its connect(). Every call asks Android and can come from any thread.
namespace picked
{
struct Document
{
    std::filesystem::path name;
    bool is_folder = false;
    uint64_t size = 0;
    int64_t changed = 0; /// milliseconds since 1970
};

template <typename T>
using Answer = std::expected<T, std::error_code>;

/// By the path alone, also when there is no such document.
bool isPicked(const std::filesystem::path & path);
/// The drive the document is on, as an ordinary path.
std::filesystem::path driveOf(const std::filesystem::path & path);

/// no_such_file_or_directory only when Android has said so, and no_such_device when the whole picked folder is not there.
Answer<Document> find(const std::filesystem::path & path);
Answer<std::vector<Document>> list(const std::filesystem::path & folder);
/// Like open() of the system, with errno. O_EXCL never opens a file that was there.
int open(const std::filesystem::path & file, int flags);
/// Never replaces, and gives file_exists for a taken name. Another folder and another name at once take two steps: a crash
/// between them leaves the file in the new folder with its old name, which must be free there.
std::error_code rename(const std::filesystem::path & from, const std::filesystem::path & to);
/// Only files.
std::error_code remove(const std::filesystem::path & file);
std::error_code createFolder(const std::filesystem::path & folder);
}
