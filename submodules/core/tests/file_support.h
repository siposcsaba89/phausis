#pragma once

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <core/edit_files.h>
#include "test_support.h"

namespace fs = std::filesystem;

inline bool startsWith(const fs::path & name, const fs::path & start)
{
    return std::ranges::mismatch(name.native(), start.native(), {}, ::towlower, ::towlower).in2 == start.native().end();
}

inline const fs::path FALLBACK = testPath("C:/app data"), EXPORT_LIST = testPath("C:/app data/exports.json");

class FakeFiles : public core::FileSystem
{
public:
    bool exists(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        ++questions;
        return files.contains(file);
    }
    bool isFolder(const fs::path & path) override
    {
        const std::lock_guard lock(mutex);
        return folders.contains(path) || std::ranges::any_of(files, [&](const auto & file) {
            return file.first != path && std::ranges::mismatch(file.first, path).in2 == path.end();
        });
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
    model::Result<std::unique_ptr<model::FileReader>> open(const fs::path &) override
    {
        return error(ErrorCode::Unsupported);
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
    bool replacesInOneStep(const fs::path & file) const override
    {
        return replaces || file.parent_path() == FALLBACK;
    }
    bool keepsDates(const fs::path &) const override
    {
        return keeps_dates;
    }
    model::Result<void> replace(const fs::path & from, const fs::path & to) override
    {
        const std::lock_guard lock(mutex);
        if (!replacesInOneStep(to))
            return error(ErrorCode::Unsupported);
        if (crash_before_replace)
            throw std::runtime_error("crash");
        return fails() ? error(ErrorCode::IoFailure) : move(from, to);
    }
    model::Result<void> rename(const fs::path & from, const fs::path & to) override
    {
        {
            const std::lock_guard lock(mutex);
            if (fails())
                return error(ErrorCode::IoFailure);
            if (files.contains(to))
                return error(ErrorCode::AlreadyExists);
            if (const auto moved = move(from, to); !moved)
                return moved;
        }
        if (after_rename)
            after_rename(to);
        return {};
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
    model::Result<std::vector<fs::path>> fileNames(const fs::path & folder, const fs::path & start = {}) override
    {
        const std::lock_guard lock(mutex);
        std::vector<fs::path> result;
        for (const auto & [path, text] : files)
            if (path.parent_path() == folder && startsWith(path.filename(), start))
                result.push_back(path.filename());
        return result;
    }
    model::Result<std::vector<fs::path>> folderNames(const fs::path & folder, const fs::path & start = {}) override
    {
        const std::lock_guard lock(mutex);
        std::set<fs::path> result;
        for (const auto & [path, text] : files)
            for (fs::path inside = path.parent_path(); inside.has_relative_path(); inside = inside.parent_path())
                if (inside.parent_path() == folder && startsWith(inside.filename(), start))
                    result.insert(inside.filename());
        return std::vector(result.begin(), result.end());
    }
    model::Result<std::vector<core::Subfolder>> subfolders(const fs::path & folder) override
    {
        std::vector<core::Subfolder> result;
        for (const auto names = *folderNames(folder); const fs::path & name : names)
            result.push_back({name, hidden_folders.contains(folder / name)});
        return result;
    }
    /// The times are in seconds. Modified is later than created, as on a card.
    model::Result<std::vector<core::ListedFile>> listFiles(const fs::path & folder) override
    {
        if (missing_folders.contains(folder))
            return error(ErrorCode::NotFound);
        std::vector<core::ListedFile> result;
        for (const auto names = *folderNames(folder); const fs::path & name : names)
            result.push_back({name, true});
        const std::lock_guard lock(mutex);
        for (const auto & [path, text] : files)
            if (path.parent_path() == folder)
            {
                const std::chrono::local_seconds time{std::chrono::seconds(times[path])};
                result.push_back({path.filename(), false, text.size(), {times[path], times[path] + 1}, time, time + std::chrono::seconds(1)});
            }
        return result;
    }
    model::Result<void> stream(const fs::path & file, bool, const core::DataSink & sink) override
    {
        const auto text = read(file, std::string::npos);
        if (!text)
            return std::unexpected(text.error());
        const size_t half = text->size() / 2;
        if (const auto taken = sink(std::string_view(*text).substr(0, half)); !taken)
            return taken;
        if (in_the_middle)
            in_the_middle(file);
        if (missing_folders.contains(testPath(testDrive(file).string() + "/")))
            return error(ErrorCode::IoFailure);
        return sink(std::string_view(*text).substr(half));
    }
    model::Result<std::unique_ptr<core::NewFile>> createFile(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        if (fails())
            return error(ErrorCode::IoFailure);
        if (!files.emplace(file, "").second)
            return error(ErrorCode::AlreadyExists);
        return std::make_unique<Writer>(*this, file);
    }
    model::Result<bool> isSameDrive(const fs::path & file, const fs::path & folder) override
    {
        return testDrive(file) == testDrive(folder);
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

    model::Result<uint64_t> freeSpace(const fs::path &) override
    {
        return free_space;
    }
    model::Result<core::FileStamp> stamp(const fs::path & file) override
    {
        const std::lock_guard lock(mutex);
        return stampOf(file);
    }
    model::Result<core::FileStamp> copy(const fs::path & file, const fs::path & new_file,
        const core::CopyProgress & progress) override
    {
        std::string text;
        {
            const std::lock_guard lock(mutex);
            const auto stamp = stampOf(file);
            if (!stamp)
                return stamp;
            if (files.contains(new_file))
                return error(ErrorCode::AlreadyExists);
            const bool failed = fails();
            text = files[file];
            files[new_file] = text.substr(0, text.size() / 2);
            if (failed)
                return error(ErrorCode::IoFailure);
        }
        if (!progress(text.size()))
            return error(ErrorCode::Cancelled);
        const std::lock_guard lock(mutex);
        files[new_file] = bad_copies ? text + "?" : text;
        times[new_file] = times[file];
        return stampOf(file);
    }
    model::Result<uint64_t> countEqual(const fs::path & file, const fs::path & copy,
        const core::CopyProgress & progress) override
    {
        const auto first = read(file, std::string::npos), second = read(copy, std::string::npos);
        if (!first || !second)
            return error(ErrorCode::IoFailure);
        if (!progress(second->size()))
            return error(ErrorCode::Cancelled);
        return std::mismatch(first->begin(), first->end(), second->begin(), second->end()).first - first->begin();
    }
    std::vector<core::LeftFile> removeCopied(const std::vector<core::VerifiedCopy> & copies) override
    {
        if (before_removing)
            before_removing();
        const std::lock_guard lock(mutex);
        std::vector<core::LeftFile> left;
        bool stop = std::ranges::any_of(copies, [&](const core::VerifiedCopy & copy) {
            return write_protected.contains(copy.original()) || stampOf(copy.original()) != copy.originalStamp() ||
                stampOf(copy.copy()) != copy.copyStamp() || files[copy.original()] != files[copy.copy()];
        });
        for (const core::VerifiedCopy & copy : copies)
        {
            if (!stop && !fails())
                files.erase(copy.original());
            else
            {
                left.push_back({copy.original(), "fake", true});
                stop |= copy.original() == copies.front().original();
            }
        }
        return left;
    }

    std::mutex mutex;
    std::map<fs::path, std::string> files;
    uint64_t free_space = 1ull << 40;
    bool bad_copies = false;
    std::set<fs::path> write_protected;
    std::function<void()> before_removing;
    std::set<fs::path> folders; /// made by createFolder()
    std::map<fs::path, int64_t> times;
    std::set<fs::path> read_only_folders;
    std::set<fs::path> unreadable;
    bool disk_full = false;
    bool replaces = true;
    bool keeps_dates = true;
    bool crash_before_replace = false;
    int writes = 0;
    int questions = 0; /// calls of exists()
    std::function<void(const fs::path &)> after_rename; /// gets the new name
    int changes = 0;
    std::optional<int> fail_at; /// this change of the disk
    bool fail_from_there = false; /// and all later ones, as after a crash
    std::set<fs::path> not_recyclable;
    std::map<fs::path, std::string> recycled;
    std::set<fs::path> hidden_folders;
    std::set<fs::path> missing_folders; /// the root of a drive stands for the whole drive
    std::function<void(const fs::path &)> in_the_middle; /// of reading a file
private:
    class Writer : public core::NewFile
    {
    public:
        Writer(FakeFiles & disk, fs::path file) : m_disk(disk), m_file(std::move(file)) {}
        model::Result<void> append(std::string_view data) override
        {
            const std::lock_guard lock(m_disk.mutex);
            if (m_disk.disk_full || m_disk.fails())
                return error(ErrorCode::IoFailure);
            m_disk.files[m_file] += data;
            return {};
        }
        model::Result<void> rewriteStart(std::string_view data) override
        {
            const std::lock_guard lock(m_disk.mutex);
            if (m_disk.disk_full || m_disk.fails())
                return error(ErrorCode::IoFailure);
            m_disk.files[m_file].replace(0, data.size(), data);
            return {};
        }
        model::Result<void> finish(const core::FileTimes & times) override
        {
            const std::lock_guard lock(m_disk.mutex);
            if (m_disk.fails())
                return error(ErrorCode::IoFailure);
            if (!m_disk.keeps_dates && (times.created || times.modified))
                return error(ErrorCode::AccessDenied);
            if (m_disk.bad_copies)
                m_disk.files[m_file].back() ^= 1;
            m_disk.times[m_file] = times.modified.value_or(0);
            return {};
        }
    private:
        FakeFiles & m_disk;
        fs::path m_file;
    };

    bool fails()
    {
        const int change = changes++;
        return fail_at && (change == *fail_at || (fail_from_there && change > *fail_at));
    }
    model::Result<core::FileStamp> stampOf(const fs::path & file)
    {
        const auto it = files.find(file);
        if (unreadable.contains(file))
            return error(ErrorCode::Busy);
        if (it == files.end())
            return error(ErrorCode::NotFound);
        return core::FileStamp{it->second.size(), times[file], 0, std::hash<std::string>()(core::toUtf8(file))};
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

inline const model::PhotoId A{testPath("D:/photos/a.CR2")}, B{testPath("D:/photos/b.CR2")}, C{testPath("D:/photos/c.CR2")};
inline fs::path editOf(const model::PhotoId & photo)
{
    return fs::path(photo.path) += ".pixellight.json";
}
