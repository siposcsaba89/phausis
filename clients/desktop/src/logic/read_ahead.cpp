#include "logic/read_ahead.h"

#include <exception>
#include <mutex>
#include <utility>
#include <log/log.h>

namespace desktop
{
namespace
{
struct FileVersion
{
    uint64_t size = 0;
    int64_t modified = 0;

    bool operator==(const FileVersion &) const = default;
};

std::optional<FileVersion> versionOf(core::FileSystem & files, const model::PhotoId & photo)
{
    const auto size = files.size(photo.path);
    const auto modified = files.modified(photo.path);
    return size && modified ? std::optional(FileVersion{*size, *modified}) : std::nullopt;
}

struct DecodedPhoto
{
    FileVersion version;
    model::PhotoInfo info;
    std::vector<std::byte> samples;
};
}

struct ReadAhead::State
{
    const std::shared_ptr<model::PhotoSource> source;
    const std::shared_ptr<core::FileSystem> files;
    const Measure measure;
    std::mutex mutex;
    std::optional<model::PhotoId> wanted;
    std::optional<DecodedPhoto> decoded; /// the wanted one
    bool is_working = false;

    std::optional<DecodedPhoto> decode(const model::PhotoId & photo) const
    {
        try
        {
            const auto version = versionOf(*files, photo);
            auto info = source->readInfo(photo);
            if (!version || !info)
                return std::nullopt;
            auto samples = source->readSensorData(photo);
            if (!samples)
                return std::nullopt;
            measure(*info, *samples);
            return DecodedPhoto{*version, std::move(*info), std::move(*samples)};
        }
        catch (const std::exception &)
        {
            // who opens the photo gets the error
        }
        return std::nullopt;
    }

    void decodeWanted()
    {
        std::unique_lock lock(mutex);
        for (std::optional<model::PhotoId> last; wanted && wanted != last;)
        {
            last = wanted;
            lock.unlock();
            std::optional<DecodedPhoto> photo = decode(*last);
            lock.lock();
            if (wanted == last)
                decoded = std::move(photo);
        }
        is_working = false;
    }

    bool has(const model::PhotoId & photo, const std::optional<FileVersion> & version) const
    {
        return decoded && wanted == photo && decoded->version == version;
    }
};

ReadAhead::ReadAhead(std::shared_ptr<model::PhotoSource> source, std::shared_ptr<core::FileSystem> files, Measure measure) :
    m_state(new State{std::move(source), std::move(files), std::move(measure)})
{
}

void ReadAhead::prepare(const model::PhotoId & photo, core::Workers & workers)
{
    {
        const std::lock_guard lock(m_state->mutex);
        if (m_state->wanted == photo)
            return;
        m_state->wanted = photo;
        m_state->decoded.reset();
        if (std::exchange(m_state->is_working, true))
            return;
    }
    workers.run(core::WorkKind::Load, [state = m_state] { state->decodeWanted(); });
}

void ReadAhead::drop()
{
    const std::lock_guard lock(m_state->mutex);
    m_state->wanted.reset();
    m_state->decoded.reset();
}

model::Result<model::PhotoInfo> ReadAhead::readInfo(const model::PhotoId & photo)
{
    const auto version = versionOf(*m_state->files, photo);
    {
        const std::lock_guard lock(m_state->mutex);
        if (m_state->has(photo, version))
            return m_state->decoded->info;
    }
    return m_state->source->readInfo(photo);
}

model::Result<std::vector<std::byte>> ReadAhead::readSensorData(const model::PhotoId & photo)
{
    const auto version = versionOf(*m_state->files, photo);
    std::optional<DecodedPhoto> decoded;
    {
        const std::lock_guard lock(m_state->mutex);
        if (m_state->has(photo, version))
            decoded = std::move(m_state->decoded);
        m_state->wanted.reset();
        m_state->decoded.reset();
    }
    if (!decoded)
        return m_state->source->readSensorData(photo);
    logging::info("Photo {} was read ahead", logging::quoted(photo.path));
    return std::move(decoded->samples);
}

model::Result<model::Image> ReadAhead::readPreview(const model::PhotoId & photo, int32_t preferred_width)
{
    return m_state->source->readPreview(photo, preferred_width);
}

model::Result<model::JpegInfo> ReadAhead::readJpegInfo(const std::filesystem::path & jpeg)
{
    return m_state->source->readJpegInfo(jpeg);
}

model::Result<model::StoredThumbnail> ReadAhead::readThumbnail(const std::filesystem::path & file, bool is_raw)
{
    return m_state->source->readThumbnail(file, is_raw);
}

model::Result<model::StoredThumbnail> ReadAhead::decodeThumbnail(std::span<const std::byte> jpeg)
{
    return m_state->source->decodeThumbnail(jpeg);
}
}
