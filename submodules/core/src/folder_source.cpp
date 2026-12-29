#include "core/import_source.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <string_view>
#include <span>
#include <utility>
#include "core/jpeg_pairs.h"
#include <core/local_time.h>
#include "desktop_camera.h"
#include "photo_data.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
/// The camera writes both times within a few seconds. Later the creation time is that of a copy.
const std::chrono::seconds LONGEST_WRITING{10};
const std::chrono::seconds LARGEST_DIFFERENCE{120};
const std::array<std::string_view, 2> SYSTEM_FOLDERS = {"System Volume Information", "$RECYCLE.BIN"};

std::unexpected<model::Error> cancelled()
{
    return std::unexpected(model::Error{model::ErrorCode::Cancelled, "the reading was cancelled"});
}

/// It has the file system, but uses only the functions that read.
class FolderSource final : public ImportSource
{
public:
    FolderSource(std::shared_ptr<FileSystem> disk, std::shared_ptr<model::PhotoSource> photos, fs::path folder) :
        m_disk(std::move(disk)), m_photos(std::move(photos)), m_folder(std::move(folder)),
        m_is_camera(isDesktopCamera(m_folder)),
        m_has_camera_times(m_is_camera && toUtf8(m_folder).contains("gphoto2:"))
    {
    }

    model::Result<std::vector<fs::path>> list(const std::function<bool(SourceFile)> & on_file) override
    {
        m_cancelled = false;
        std::vector<fs::path> unread, waiting = {m_folder};
        while (!waiting.empty())
        {
            const fs::path folder = std::move(waiting.back());
            waiting.pop_back();
            auto files = m_disk->listFiles(folder);
            if (!files && folder == m_folder)
                return std::unexpected(files.error());
            if (!files)
                unread.push_back(folder);
            for (ListedFile & file : files.value_or(std::vector<ListedFile>()))
            {
                if (m_cancelled)
                    return cancelled();
                if (!file.is_folder && !on_file({folder / file.name, {}, file.size, takenAt(folder / file.name, file), file.times}))
                    return cancelled();
                if (file.is_folder && std::ranges::none_of(SYSTEM_FOLDERS,
                    [&](std::string_view name) { return isSameName(name, file.name); }))
                    waiting.push_back(folder / file.name);
            }
        }
        // A card that was pulled out is not a card with fewer photos.
        if (!unread.empty())
            if (const auto root = m_disk->listFiles(m_folder); !root)
                return std::unexpected(root.error());
        return unread;
    }

    model::Result<void> read(const SourceFile & file, const DataSink & sink) override
    {
        m_cancelled = false;
        bool sink_failed = false;
        const auto read = m_disk->stream(file.path, false, [&](std::string_view data) -> model::Result<void> {
            const auto taken = m_cancelled ? cancelled() : sink(data);
            sink_failed = !taken;
            return taken;
        });
        return sink_failed ? read : read.transform_error([this](const model::Error & problem) { return orGone(problem); });
    }

    model::Result<model::StoredThumbnail> readThumbnail(const SourceFile & file) override
    {
        const bool is_raw = isRawName(file.path);
        if (!m_photos || (!is_raw && !isJpegName(file.path)))
            return ImportSource::readThumbnail(file);
        if (m_is_camera)
            if (const auto jpeg = readDesktopThumbnail(file.path))
                if (auto thumbnail = m_photos->decodeThumbnail(std::as_bytes(std::span(*jpeg))))
                    return thumbnail;
        return m_photos->readThumbnail(file.path, is_raw).transform_error([this](const model::Error & problem) { return orGone(problem); });
    }

    model::Result<bool> isSame(const SourceFile & file, const fs::path & copy, const CopyProgress & progress) override
    {
        m_cancelled = false;
        const auto equal = m_disk->countEqual(file.path, copy, [&](uint64_t size) { return !m_cancelled && progress(size); });
        if (!equal)
            return std::unexpected(equal.error());
        const auto size = m_disk->size(copy);
        if (!size)
            return std::unexpected(size.error());
        return *equal == file.size && *size == file.size;
    }

    void cancel() override
    {
        m_cancelled = true;
    }

    fs::path folder() const override
    {
        return m_folder;
    }
private:
    /// Without the folder every other file would fail too.
    model::Error orGone(const model::Error & problem)
    {
        return m_disk->listFiles(m_folder) ? problem :
            model::Error{model::ErrorCode::Disconnected, toUtf8(m_folder) + " is gone: " + problem.message};
    }

    std::optional<std::chrono::local_seconds> takenAt(const fs::path & path, const ListedFile & file)
    {
        const bool is_copy = !file.created || (file.modified && *file.created > *file.modified + LONGEST_WRITING);
        if (!is_copy)
            return file.created;
        const auto utc = file.modified.and_then(fromLocalTime).transform([](std::chrono::sys_seconds time) {
            return std::chrono::local_seconds(time.time_since_epoch());
        });
        if (m_clock != CameraClock::Unknown)
            return m_clock == CameraClock::Utc ? utc : file.modified;
        if (m_photos && (isRawName(path) || isJpegName(path)))
            if (const auto data = readPhotoData(*m_photos, path, isRawName(path)); data && data->time)
            {
                if (m_has_camera_times && utc)
                    learnClock(*data->time, *file.modified, *utc);
                return data->time;
            }
        return file.modified;
    }

    /// Some cameras give their local time as if it were UTC. One photo tells it, so that not every one has to be opened.
    void learnClock(std::chrono::local_seconds taken, std::chrono::local_seconds local, std::chrono::local_seconds utc)
    {
        const bool is_local = std::chrono::abs(taken - local) <= LARGEST_DIFFERENCE;
        const bool is_utc = std::chrono::abs(taken - utc) <= LARGEST_DIFFERENCE;
        if (is_local != is_utc)
            m_clock = is_utc ? CameraClock::Utc : CameraClock::Local;
    }

    enum class CameraClock { Unknown, Local, Utc };

    std::shared_ptr<FileSystem> m_disk;
    std::shared_ptr<model::PhotoSource> m_photos;
    fs::path m_folder;
    bool m_is_camera;
    bool m_has_camera_times; /// on a phone they can be those of copying
    CameraClock m_clock = CameraClock::Unknown;
    std::atomic<bool> m_cancelled = false;
};
}

model::Result<model::StoredThumbnail> ImportSource::readThumbnail(const SourceFile &)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported, "there is no thumbnail"});
}

model::Result<bool> ImportSource::isSame(const SourceFile &, const fs::path &, const CopyProgress &)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the source gives a file only once"});
}

fs::path ImportSource::folder() const
{
    return {};
}

std::shared_ptr<ImportSource> openFolderSource(std::shared_ptr<FileSystem> disk, std::shared_ptr<model::PhotoSource> photos, fs::path folder)
{
    return std::make_shared<FolderSource>(std::move(disk), std::move(photos), std::move(folder));
}
}
