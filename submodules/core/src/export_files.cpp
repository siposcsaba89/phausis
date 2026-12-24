#include "core/export_files.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "exceptions.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MAX_ENTRIES = 10000;

struct Entry
{
    std::string path;
    uint64_t size = 0;
    int64_t time = 0;

    bool operator==(const Entry &) const = default;
};

model::Result<Entry> describe(FileSystem & files, const fs::path & file)
{
    const auto size = files.size(file);
    if (!size)
        return std::unexpected(size.error());
    const auto time = files.modified(file);
    if (!time)
        return std::unexpected(time.error());
    return Entry{toUtf8(file), *size, *time};
}

model::Result<std::vector<Entry>> readList(FileSystem & files, const fs::path & list_file)
{
    std::vector<Entry> result;
    const auto text = files.read(list_file);
    if (!text && text.error().code != model::ErrorCode::NotFound)
        return std::unexpected(text.error());
    if (!text)
        return result;
    try
    {
        const auto json = nlohmann::json::parse(*text);
        for (const auto & file : json.at("files"))
            result.push_back({file.at("path").get<std::string>(), file.at("size").get<uint64_t>(),
                file.at("time").get<int64_t>()});
    }
    catch (const std::exception &)
    {
        return std::unexpected(model::Error{model::ErrorCode::Corrupt, "the list of exported files is damaged"});
    }
    return result;
}

model::Result<std::vector<Entry>> emptyWhenDamaged(model::Result<std::vector<Entry>> list)
{
    return !list && list.error().code == model::ErrorCode::Corrupt ? std::vector<Entry>() : std::move(list);
}

std::string toText(const std::vector<Entry> & entries)
{
    nlohmann::ordered_json json{{"format_version", 1}, {"files", nlohmann::ordered_json::array()}};
    for (const Entry & entry : entries)
        json["files"].push_back({{"path", entry.path}, {"size", entry.size}, {"time", entry.time}});
    return json.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

fs::path numbered(const fs::path & name, int number, const char * extension)
{
    fs::path result = name;
    if (number > 1)
        result += std::format(" ({})", number);
    return result += extension;
}
}

fs::path defaultExportList()
{
    return applicationDataFolder() / "exports.json";
}

ExportFiles::ExportFiles(std::shared_ptr<FileSystem> files, fs::path list_file) :
    m_files(std::move(files)), m_list_file(std::move(list_file))
{
}

model::Result<fs::path> ExportFiles::write(model::ImageWriter & writer, const model::Image & image,
    const ImageOptions & options, const ExportTarget & target, std::set<fs::path> & keep)
{
    std::unique_lock lock(m_mutex);
    const auto folder = m_files->realPath(target.folder);
    if (!folder)
        return std::unexpected(folder.error());
    const auto * jpeg = std::get_if<model::JpegOptions>(&options);
    const auto * tiff = std::get_if<model::TiffOptions>(&options);
    for (int number = 1;; ++number)
    {
        const fs::path file = *folder / numbered(target.name, number, tiff ? ".tif" : ".jpg");
        m_written.wait(lock, [&] { return !m_writing.contains(file); });
        const bool exists = m_files->exists(file);
        if (exists && !(target.replace && !keep.contains(file) && isOwn(file)))
            continue;
        const auto existing = exists ? model::ExistingFile::Replace : model::ExistingFile::Keep;
        m_writing.insert(file);
        lock.unlock();
        const auto written = withoutExceptions([&] {
            return tiff ? writer.writeTiff(image, file, *tiff, existing) : writer.writeJpeg(image, file, *jpeg, existing);
        });
        lock.lock();
        m_writing.erase(file);
        m_written.notify_all();
        if (written)
        {
            keep.insert(file);
            remember(file);
            return file;
        }
        if (exists || written.error().code != model::ErrorCode::AlreadyExists)
            return std::unexpected(written.error());
    }
}

model::Result<bool> ExportFiles::wasExported(const fs::path & file)
{
    const std::lock_guard lock(m_mutex);
    return readList(*m_files, m_list_file).transform([&](const std::vector<Entry> & entries) {
        return std::ranges::contains(entries, toUtf8(fs::path(file).make_preferred()), &Entry::path);
    });
}

bool ExportFiles::isOwn(const fs::path & file)
{
    if (m_files->realPath(file) != file)
        return false;
    const auto entries = readList(*m_files, m_list_file);
    const auto now = describe(*m_files, file);
    return entries && now && std::ranges::contains(*entries, *now);
}

/// A file that cannot be remembered counts as foreign later, so this is no failure of the export.
void ExportFiles::remember(const fs::path & file)
{
    auto entries = emptyWhenDamaged(readList(*m_files, m_list_file));
    const auto now = describe(*m_files, file);
    if (!entries || !now)
        return;
    std::erase_if(*entries, [&](const Entry & entry) { return entry.path == now->path; });
    entries->push_back(*now);
    if (entries->size() > MAX_ENTRIES)
        entries->erase(entries->begin(), entries->end() - MAX_ENTRIES);
    if (m_files->createFolders(m_list_file.parent_path()))
        static_cast<void>(writeInOneStep(*m_files, m_list_file, toText(*entries)));
}
}
