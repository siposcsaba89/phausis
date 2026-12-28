#include "rawio/profile_files.h"

#include <algorithm>
#include <utility>
#include "failure.h"
#include "look_store.h"
#include "profile_list.h"

namespace fs = std::filesystem;

namespace rawio
{
namespace
{
std::vector<fs::path> profilePaths(const fs::path & path)
{
    if (!fs::is_directory(path))
        return {path};
    std::vector<fs::path> files;
    for (const fs::directory_entry & entry : fs::directory_iterator(path))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::ranges::sort(files);
    return files;
}
}

ReadLooks readLooks(const model::OpenFile & open, std::span<const fs::path> paths)
{
    ReadLooks result;
    for (const fs::path & path : paths)
    {
        const auto files = guarded(path, [&] { return profilePaths(path); });
        if (!files)
        {
            result.problems.push_back(files.error().message);
            continue;
        }
        for (const fs::path & file : *files)
            if (auto look = guarded(file, [&] { return parseLook(readSmallJson(open, file)); }))
                result.looks.push_back({std::make_shared<const LookFile>(std::move(*look)), file});
            else
                result.problems.push_back(look.error().message);
    }
    return result;
}

std::vector<std::shared_ptr<const LookFile>> uniqueLooks(ReadLooks & read)
{
    std::vector<std::shared_ptr<const LookFile>> looks;
    for (const auto & [file, path] : read.looks)
    {
        const auto same = std::ranges::find(looks, file->info.id, [](const auto & look) { return look->info.id; });
        if (same == looks.end())
            looks.push_back(file);
        else if ((*same)->content != file->content)
            read.problems.push_back(toUtf8(path.filename()) + ": another profile is already named " +
                color::toString(file->info.id));
    }
    return looks;
}

ProfileFiles readProfileFiles(const model::OpenFile & open, std::span<const fs::path> paths)
{
    ReadLooks read = readLooks(open, paths);
    std::vector<StoredLook> stored;
    for (auto & file : uniqueLooks(read))
        stored.push_back({file, file->info});
    return {std::make_shared<LookStore>(std::move(stored)), std::move(read.problems)};
}
}
