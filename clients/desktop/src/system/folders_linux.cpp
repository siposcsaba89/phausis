#include "system/folders.h"

#include <system_error>
#include <core/file_system.h>

namespace fs = std::filesystem;

namespace desktop::system
{
namespace
{
constexpr size_t MOST_ENTRIES = 1000;

bool isVisibleFolder(const fs::directory_entry & entry)
{
    std::error_code ignored;
    return entry.is_directory(ignored) && !entry.path().filename().native().starts_with('.');
}
}

model::Result<std::vector<fs::path>> folderNames(core::FileSystem &, const fs::path & folder)
{
    std::vector<fs::path> names;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (isVisibleFolder(*it))
            names.push_back(it->path().filename());
    if (!error)
        return names;
    return std::unexpected(model::Error{error == std::errc::permission_denied ? model::ErrorCode::AccessDenied :
        error == std::errc::no_such_file_or_directory ? model::ErrorCode::NotFound : model::ErrorCode::IoFailure,
        error.message()});
}

FolderContent contentOf(core::FileSystem &, const fs::path & folder)
{
    std::error_code error;
    size_t entries = 0;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (isVisibleFolder(*it) || ++entries == MOST_ENTRIES)
            return FolderContent::HasFolders;
    return error ? FolderContent::Unreadable : FolderContent::NoFolders;
}
}
