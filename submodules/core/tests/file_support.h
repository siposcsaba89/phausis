#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <core/edit_files.h>
#include "test_support.h"

namespace fs = std::filesystem;

class FakeFiles : public core::FileSystem
{
public:
    bool exists(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        return files.contains(file);
    }
    model::Result<uint64_t> size(const fs::path & file) override
    {
        const auto text = read(file, std::string::npos);
        return text ? model::Result<uint64_t>(text->size()) : std::unexpected(text.error());
    }
    model::Result<int64_t> modified(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        return times[file];
    }
    model::Result<fs::path> realPath(const fs::path & file) override
    {
        return fs::path(file).make_preferred();
    }
    model::Result<std::string> read(const fs::path & file, size_t limit) override
    {
        const std::lock_guard lock(mutex);
        if (unreadable.contains(file))
            return error(ErrorCode::IoFailure);
        const auto it = files.find(file);
        if (it == files.end())
            return error(ErrorCode::NotFound);
        return it->second.substr(0, limit);
    }
    model::Result<void> write(const fs::path & file, std::string_view data) override
    {
        const std::lock_guard lock(mutex);
        ++writes;
        if (fails())
            return error(ErrorCode::IoFailure);
        if (read_only_folders.contains(file.parent_path()))
            return error(ErrorCode::AccessDenied);
        if (disk_full)
            return error(ErrorCode::IoFailure);
        files[file] = data;
        times[file] = writes;
        return {};
    }
    model::Result<void> replace(const fs::path & from, const fs::path & to) override
    {
        const std::lock_guard lock(mutex);
        if (crash_before_replace)
            throw std::runtime_error("crash");
        return fails() ? error(ErrorCode::IoFailure) : move(from, to);
    }
    model::Result<void> rename(const fs::path & from, const fs::path & to) override
    {
        const std::lock_guard lock(mutex);
        if (fails())
            return error(ErrorCode::IoFailure);
        return files.contains(to) ? error(ErrorCode::AlreadyExists) : move(from, to);
    }
    model::Result<void> remove(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        if (fails())
            return error(ErrorCode::IoFailure);
        if (read_only_folders.contains(file.parent_path()))
            return error(ErrorCode::AccessDenied);
        return files.erase(file) ? model::Result<void>() : error(ErrorCode::NotFound);
    }
    model::Result<void> createFolders(const fs::path &) override
    {
        return {};
    }
    model::Result<void> createFolder(const fs::path & folder) override
    {
        const std::lock_guard lock(mutex);
        if (fails())
            return error(ErrorCode::IoFailure);
        return folders.insert(folder).second ? model::Result<void>() : error(ErrorCode::AlreadyExists);
    }
    model::Result<void> removeEmptyFolder(const fs::path & folder) override
    {
        const std::lock_guard lock(mutex);
        for (const auto & [path, text] : files)
            if (path.parent_path() == folder)
                return error(ErrorCode::NotEmpty);
        return folders.erase(folder) ? model::Result<void>() : error(ErrorCode::NotFound);
    }
    model::Result<std::vector<fs::path>> fileNames(const fs::path & folder) override
    {
        const std::lock_guard lock(mutex);
        std::vector<fs::path> result;
        for (const auto & [path, text] : files)
            if (path.parent_path() == folder)
                result.push_back(path.filename());
        return result;
    }
    model::Result<std::vector<fs::path>> folderNames(const fs::path & folder) override
    {
        const std::lock_guard lock(mutex);
        std::set<fs::path> result;
        for (const auto & [path, text] : files)
            for (fs::path inside = path.parent_path(); inside.has_relative_path(); inside = inside.parent_path())
                if (inside.parent_path() == folder)
                    result.insert(inside.filename());
        return std::vector(result.begin(), result.end());
    }
    model::Result<bool> isSameDrive(const fs::path & file, const fs::path & folder) override
    {
        return file.root_name() == folder.root_name();
    }
    model::Result<void> canRecycle(const fs::path & file) override
    {
        return not_recyclable.contains(file) ? error(ErrorCode::Unsupported) : model::Result<void>();
    }
    model::Result<fs::path> recycle(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        if (fails())
            return error(ErrorCode::IoFailure);
        const auto found = files.extract(file);
        if (found.empty())
            return error(ErrorCode::NotFound);
        recycled[file] = found.mapped();
        return fs::path();
    }

    std::mutex mutex;
    std::map<fs::path, std::string> files;
    std::set<fs::path> folders; /// made by createFolder()
    std::map<fs::path, int64_t> times;
    std::set<fs::path> read_only_folders;
    std::set<fs::path> unreadable;
    bool disk_full = false;
    bool crash_before_replace = false;
    int writes = 0;
    int changes = 0;
    std::optional<int> fail_at; /// this change of the disk
    bool fail_from_there = false; /// and all later ones, as after a crash
    std::set<fs::path> not_recyclable;
    std::map<fs::path, std::string> recycled;
private:
    bool fails()
    {
        const int change = changes++;
        return fail_at && (change == *fail_at || (fail_from_there && change > *fail_at));
    }
    static std::unexpected<model::Error> error(ErrorCode code)
    {
        return std::unexpected(model::Error{code, "fake"});
    }
    model::Result<void> move(const fs::path & from, const fs::path & to)
    {
        if (read_only_folders.contains(to.parent_path()))
            return error(ErrorCode::AccessDenied);
        const auto it = files.find(from);
        if (it == files.end())
            return error(ErrorCode::NotFound);
        files[to] = std::move(it->second);
        files.erase(from);
        times[to] = times[from];
        return {};
    }
};

inline const model::PhotoId A{"D:/photos/a.CR2"}, B{"D:/photos/b.CR2"}, C{"D:/photos/c.CR2"};
inline const fs::path FALLBACK = "C:/app data", EXPORT_LIST = "C:/app data/exports.json";

inline fs::path editOf(const model::PhotoId & photo)
{
    return fs::path(photo.path) += ".pixellight.json";
}
