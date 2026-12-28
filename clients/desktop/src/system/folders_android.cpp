#include <system/folders.h>

#include <algorithm>
#include <utility>
#include <picked/documents.h>
#include <system/android_calls.h>

namespace fs = std::filesystem;

namespace desktop::system
{
std::vector<Drive> drives()
{
    std::vector<Drive> drives;
    const std::vector<std::string> texts = android::askTexts("drives");
    for (size_t i = 0; i + 1 < texts.size(); i += 2)
        drives.push_back({texts[i], texts[i + 1], false, picked::isPicked(texts[i])});
    return drives;
}

std::optional<std::string> driveLabel(const Drive & drive)
{
    return drive.is_picked && !picked::find(drive.path) ? std::nullopt : std::optional(drive.label);
}

model::Result<std::vector<fs::path>> folderNames(core::FileSystem & files, const fs::path & folder)
{
    return files.subfolders(folder).transform([](std::vector<core::Subfolder> && subfolders) {
        std::vector<fs::path> names;
        for (core::Subfolder & subfolder : subfolders)
            if (!subfolder.is_hidden)
                names.push_back(std::move(subfolder.name));
        return names;
    });
}

FolderContent contentOf(core::FileSystem & files, const fs::path & folder)
{
    if (picked::isPicked(folder)) // reading all of them to know it would take seconds
        return files.isFolder(folder) ? FolderContent::Unknown : FolderContent::Unreadable;
    const auto names = folderNames(files, folder);
    return !names ? FolderContent::Unreadable : names->empty() ? FolderContent::NoFolders : FolderContent::HasFolders;
}
}
