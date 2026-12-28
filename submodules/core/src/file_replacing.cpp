#include <file_replacing.h>

#include <algorithm>
#include <set>

namespace fs = std::filesystem;

namespace core
{
namespace
{
const fs::path ENDING(".pixellight-old");
const int ATTEMPTS = 3;

bool isNameOfOld(const fs::path & name)
{
    return name.native().ends_with(ENDING.native());
}
}

fs::path nameOfOld(fs::path file)
{
    return file += ENDING;
}

void tidy(FileSystem & files, const fs::path & file)
{
    const fs::path old = nameOfOld(file);
    if (files.exists(old))
        static_cast<void>(files.exists(file) ? files.remove(old) : files.rename(old, file));
}

model::Result<void> replaceFile(FileSystem & files, const fs::path & from, const fs::path & to)
{
    if (files.replacesInOneStep(to))
        return files.replace(from, to);
    if (files.isFolder(to))
        return std::unexpected(model::Error{model::ErrorCode::AccessDenied, toUtf8(to) + " is a folder"});
    const fs::path old = nameOfOld(to);
    for (int attempt = 1;; ++attempt)
    {
        tidy(files, to);
        const auto moved = files.rename(to, old);
        if (!moved && moved.error().code != model::ErrorCode::NotFound)
            return moved;
        const auto named = files.rename(from, to);
        if (named)
        {
            if (moved)
                static_cast<void>(files.remove(old));
            return named;
        }
        const bool was_brought_back = moved && named.error().code == model::ErrorCode::AlreadyExists && !files.exists(old);
        if (was_brought_back && attempt < ATTEMPTS)
            continue;
        if (moved)
            static_cast<void>(files.rename(old, to));
        return named;
    }
}

bool bringBack(FileSystem & files, const fs::path & file)
{
    const fs::path old = nameOfOld(file);
    if (files.exists(old) && files.rename(old, file))
        return true;
    return !files.replacesInOneStep(file) && files.exists(file);
}

void bringBackAll(FileSystem & files, const fs::path & folder, std::vector<fs::path> & names)
{
    if (std::ranges::none_of(names, isNameOfOld))
        return;
    const std::set<fs::path> all(names.begin(), names.end());
    for (fs::path & name : names)
        if (isNameOfOld(name))
        {
            const fs::path file = name.stem();
            if (!all.contains(file) && bringBack(files, folder / file))
                name = file;
        }
}
}
