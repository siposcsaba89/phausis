#include "system/folders.h"

#include <format>
#include <system_error>
#include <core/file_system.h>
#include <windows.h>

namespace fs = std::filesystem;

namespace desktop::system
{
namespace
{
/// The function returns false to stop.
DWORD forEachFolder(const fs::path & folder, const std::function<bool(const wchar_t *)> & function)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
        FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : error; // an empty drive has not even "."
    }
    bool go_on = true;
    do
    {
        const std::wstring_view name = found.cFileName;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY && !(found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) &&
            name != L"." && name != L"..")
            go_on = function(found.cFileName);
    }
    while (go_on && FindNextFileW(search, &found));
    const DWORD error = go_on ? GetLastError() : ERROR_NO_MORE_FILES;
    FindClose(search);
    return error == ERROR_NO_MORE_FILES ? ERROR_SUCCESS : error;
}

bool isText(const fs::path & name)
{
    try
    {
        return !core::toUtf8(name).empty();
    }
    catch (const std::system_error &)
    {
        return false;
    }
}
}

std::vector<Drive> drives()
{
    std::vector<Drive> drives;
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        if (!(letters & 1u << i))
            continue;
        const std::string name{char('A' + i), ':'};
        const fs::path path(name + "\\");
        const UINT type = GetDriveTypeW(path.c_str());
        drives.push_back({path, name, type == DRIVE_REMOVABLE || type == DRIVE_CDROM});
    }
    return drives;
}

std::optional<std::string> driveLabel(const Drive & drive)
{
    DWORD old_mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode); // no message box about an empty drive
    wchar_t name[MAX_PATH + 1] = {};
    const bool is_ready = GetVolumeInformationW(drive.path.c_str(), name, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0);
    SetThreadErrorMode(old_mode, nullptr);
    if (!is_ready)
        return std::nullopt;
    if (name[0] && isText(name))
        return std::format("{} ({})", core::toUtf8(name), core::toUtf8(drive.path.root_name()));
    return core::toUtf8(drive.path.root_name());
}

model::Result<std::vector<fs::path>> folderNames(const fs::path & folder)
{
    std::vector<fs::path> names;
    const DWORD error = forEachFolder(folder, [&](const wchar_t * name) {
        if (isText(name))
            names.emplace_back(name);
        return true;
    });
    if (error == ERROR_SUCCESS)
        return names;
    return std::unexpected(model::Error{error == ERROR_ACCESS_DENIED ? model::ErrorCode::AccessDenied :
        error == ERROR_PATH_NOT_FOUND ? model::ErrorCode::NotFound : model::ErrorCode::IoFailure,
        std::format("cannot read the folder (system error {})", error)});
}

FolderContent contentOf(const fs::path & folder)
{
    bool has_folders = false;
    const DWORD error = forEachFolder(folder, [&](const wchar_t * name) { return !(has_folders = isText(name)); });
    return error != ERROR_SUCCESS ? FolderContent::Unreadable :
        has_folders ? FolderContent::HasFolders : FolderContent::NoFolders;
}
}
