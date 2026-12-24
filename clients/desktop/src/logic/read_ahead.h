#pragma once

#include <functional>
#include <memory>
#include <core/file_system.h>
#include <core/workers.h>
#include <model/photo.h>

namespace desktop
{
/// Reads photos for the renderer, and can decode one before somebody asks for it. Whoever asks for this photo takes it away,
/// but never waits for it. Asking for the sensor data of another photo drops it. Several threads can use one object.
class ReadAhead final : public model::PhotoSource
{
public:
    /// Measuring is work that the renderer would do after reading. It runs on the worker.
    using Measure = std::function<void(model::PhotoInfo & info, std::span<const std::byte> samples)>;

    ReadAhead(std::shared_ptr<model::PhotoSource> source, std::shared_ptr<core::FileSystem> files, Measure measure);

    /// Takes the place of the photo before. Does nothing for the same photo, also when it could not be read.
    void prepare(const model::PhotoId & photo, core::Workers & workers);
    void drop();

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override;
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override;
    model::Result<model::Image> readPreview(const model::PhotoId & photo, int32_t preferred_width) override;
    model::Result<model::JpegInfo> readJpegInfo(const std::filesystem::path & jpeg) override;
    model::Result<model::StoredThumbnail> readThumbnail(const std::filesystem::path & file, bool is_raw) override;
    model::Result<model::StoredThumbnail> decodeThumbnail(std::span<const std::byte> jpeg) override;
private:
    struct State;

    const std::shared_ptr<State> m_state; /// also of the worker, which can outlive this object
};
}
