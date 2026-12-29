#include <picked/picked_files.h>

#include <algorithm>
#include <cerrno>
#include <string_view>
#include <fcntl.h>
#include <core/local_time.h>
#include <file_names.h>

namespace fs = std::filesystem;

namespace picked
{
namespace
{
constexpr std::chrono::seconds LIST_LIFE{2};
constexpr std::string_view PICTURES = "/storage/emulated/0/Pictures/";

std::unexpected<model::Error> unsupported(const fs::path & file, const char * reason)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported, core::toUtf8(file) + reason});
}

int64_t toFileTime(int64_t milliseconds)
{
    return std::chrono::duration_cast<fs::file_time_type::duration>(std::chrono::milliseconds(milliseconds)).count();
}

std::vector<fs::path> namesOf(const std::vector<Document> & documents, const fs::path & start, bool only_folders)
{
    std::vector<fs::path> names;
    const auto key = core::nameKey(start);
    for (const Document & document : documents)
        if ((!only_folders || document.is_folder) && (key.empty() || core::nameKey(document.name).starts_with(key)))
            names.push_back(document.name);
    return names;
}
}

PickedFiles::PickedFiles() :
    DiskFileSystem([this](const fs::path & file, int flags) { return openDescriptor(file, flags); })
{
}

int PickedFiles::openDescriptor(const fs::path & file, int flags)
{
    if (!isPicked(file))
        return ::open(file.c_str(), flags, 0666);
    const int descriptor = picked::open(file, flags);
    if (const int error = errno; flags != O_RDONLY)
    {
        forgetLists();
        errno = error;
    }
    return descriptor;
}

void PickedFiles::forgetLists()
{
    const std::lock_guard lock(m_mutex);
    ++m_changes;
    m_lists.clear();
}

model::Result<PickedFiles::Documents> PickedFiles::list(const fs::path & folder)
{
    const auto now = std::chrono::steady_clock::now();
    uint64_t changes = 0;
    {
        const std::lock_guard lock(m_mutex);
        std::erase_if(m_lists, [&](const auto & list) { return now - list.second.read_at > LIST_LIFE; });
        if (const auto known = m_lists.find(folder); known != m_lists.end())
            return known->second.documents;
        changes = m_changes;
    }
    auto listed = picked::list(folder);
    if (!listed)
        return core::diskFailure("read", folder, listed.error());
    const auto documents = std::make_shared<const std::vector<Document>>(std::move(*listed));
    const std::lock_guard lock(m_mutex);
    if (changes == m_changes)
        m_lists[folder] = {std::chrono::steady_clock::now(), documents};
    return documents;
}

model::Result<void> PickedFiles::change(const char * action, const fs::path & file, const std::function<std::error_code()> & step)
{
    const std::error_code error = step();
    forgetLists();
    if (error)
        return core::diskFailure(action, file, error);
    return {};
}

bool PickedFiles::exists(const fs::path & file)
{
    return isPicked(file) ? find(file).has_value() : DiskFileSystem::exists(file);
}

bool PickedFiles::isFolder(const fs::path & path)
{
    if (!isPicked(path))
        return DiskFileSystem::isFolder(path);
    const auto found = find(path);
    return found && found->is_folder;
}

model::Result<uint64_t> PickedFiles::size(const fs::path & file)
{
    if (!isPicked(file))
        return DiskFileSystem::size(file);
    const auto found = find(file);
    if (!found)
        return core::diskFailure("read", file, found.error());
    return found->size;
}

model::Result<int64_t> PickedFiles::modified(const fs::path & file)
{
    if (!isPicked(file))
        return DiskFileSystem::modified(file);
    const auto found = find(file);
    if (!found)
        return core::diskFailure("read", file, found.error());
    return toFileTime(found->changed);
}

model::Result<fs::path> PickedFiles::realPath(const fs::path & file)
{
    if (!isPicked(file))
        return DiskFileSystem::realPath(file);
    fs::path path = file.lexically_normal();
    if (!path.has_filename())
        path = path.parent_path();
    if (const auto found = find(path); !found)
        return core::diskFailure("find", file, found.error());
    return path;
}

fs::path PickedFiles::temporaryName(const fs::path & file) const
{
    const fs::path name = DiskFileSystem::temporaryName(file);
    if (!file.native().starts_with(PICTURES))
        return name;
    return file.parent_path() / ("." + name.filename().native() + file.extension().native());
}

bool PickedFiles::replacesInOneStep(const fs::path & file) const
{
    return !isPicked(file);
}

bool PickedFiles::keepsDates(const fs::path & folder) const
{
    return !isPicked(folder);
}

model::Result<void> PickedFiles::replace(const fs::path & from, const fs::path & to)
{
    if (isPicked(from) || isPicked(to))
        return unsupported(to, " cannot be replaced in one step");
    return DiskFileSystem::replace(from, to);
}

model::Result<void> PickedFiles::rename(const fs::path & from, const fs::path & to)
{
    if (!isPicked(from) && !isPicked(to))
        return DiskFileSystem::rename(from, to);
    if (isPicked(from) != isPicked(to))
        return unsupported(to, " is on another drive");
    return change("rename", from, [&] { return picked::rename(from, to); });
}

model::Result<void> PickedFiles::remove(const fs::path & file)
{
    if (!isPicked(file))
        return DiskFileSystem::remove(file);
    return change("remove", file, [&] { return picked::remove(file); });
}

model::Result<void> PickedFiles::createFolders(const fs::path & folder)
{
    if (!isPicked(folder))
        return DiskFileSystem::createFolders(folder);
    const auto found = find(folder);
    if (found && found->is_folder)
        return {};
    if (found || found.error() != std::errc::no_such_file_or_directory)
        return core::diskFailure("create", folder, found ? std::make_error_code(std::errc::file_exists) : found.error());
    if (const auto around = createFolders(folder.parent_path()); !around)
        return around;
    const auto created = createFolder(folder);
    return created || !isFolder(folder) ? created : model::Result<void>();
}

model::Result<void> PickedFiles::createFolder(const fs::path & folder)
{
    if (!isPicked(folder))
        return DiskFileSystem::createFolder(folder);
    return change("create", folder, [&] { return picked::createFolder(folder); });
}

model::Result<void> PickedFiles::removeEmptyFolder(const fs::path & folder)
{
    if (isPicked(folder))
        return unsupported(folder, " is in a picked folder, where folders cannot be deleted yet");
    return DiskFileSystem::removeEmptyFolder(folder);
}

model::Result<std::vector<fs::path>> PickedFiles::fileNames(const fs::path & folder, const fs::path & start)
{
    if (!isPicked(folder))
        return DiskFileSystem::fileNames(folder, start);
    return list(folder).transform([&](const Documents & documents) { return namesOf(*documents, start, false); });
}

model::Result<std::vector<fs::path>> PickedFiles::folderNames(const fs::path & folder, const fs::path & start)
{
    if (!isPicked(folder))
        return DiskFileSystem::folderNames(folder, start);
    return list(folder).transform([&](const Documents & documents) { return namesOf(*documents, start, true); });
}

model::Result<std::vector<core::Subfolder>> PickedFiles::subfolders(const fs::path & folder)
{
    if (!isPicked(folder))
        return DiskFileSystem::subfolders(folder);
    return folderNames(folder).transform([](const std::vector<fs::path> & names) {
        std::vector<core::Subfolder> result;
        for (const fs::path & name : names)
            result.push_back({name, name.native().starts_with('.')});
        return result;
    });
}

model::Result<std::vector<core::ListedFile>> PickedFiles::listFiles(const fs::path & folder)
{
    if (!isPicked(folder))
        return DiskFileSystem::listFiles(folder);
    return list(folder).transform([](const Documents & documents) {
        std::vector<core::ListedFile> result;
        for (const Document & document : *documents)
            result.push_back({.name = document.name, .is_folder = document.is_folder, .size = document.size,
                .times = {.modified = toFileTime(document.changed)},
                .modified = core::toLocalTime(std::chrono::sys_seconds(std::chrono::floor<std::chrono::seconds>(
                    std::chrono::milliseconds(document.changed))))});
        return result;
    });
}

model::Result<bool> PickedFiles::isSameDrive(const fs::path & file, const fs::path & folder)
{
    if (!isPicked(file) && !isPicked(folder))
        return DiskFileSystem::isSameDrive(file, folder);
    return isPicked(file) && isPicked(folder) && driveOf(file) == driveOf(folder);
}

model::Result<uint64_t> PickedFiles::freeSpace(const fs::path & folder)
{
    return DiskFileSystem::freeSpace(isPicked(folder) ? driveOf(folder) : folder);
}

model::Result<core::FileStamp> PickedFiles::copy(const fs::path & file, const fs::path & new_file, const core::CopyProgress & progress)
{
    if (!keepsDates(new_file))
        return std::unexpected(model::Error{model::ErrorCode::AccessDenied, core::toUtf8(new_file) + " cannot get the date of the original"});
    return DiskFileSystem::copy(file, new_file, progress);
}

std::vector<core::LeftFile> PickedFiles::removeCopied(const std::vector<core::VerifiedCopy> & copies)
{
    if (std::ranges::none_of(copies, isPicked, &core::VerifiedCopy::original))
        return DiskFileSystem::removeCopied(copies);
    std::vector<core::LeftFile> left;
    for (const core::VerifiedCopy & copy : copies)
        left.push_back({copy.original(), "it is in a picked folder, where originals cannot be deleted safely yet", true});
    return left;
}
}
