#pragma once

#include <memory>
#include <model/file_reader.h>
#include <model/photo.h>

#include "rawio/lens_list.h"

namespace rawio
{
class DngSdk;

/// CR2, ARW and ORF files through rawdecode, DNG files through the DNG SDK. JPEG files are only for showing. Several threads can use one object.
class PhotoFiles : public model::PhotoSource
{
public:
    /// All photos are read through the function. What a file does not tell about its lens is taken from the list, if there is one.
    explicit PhotoFiles(model::OpenFile open, std::shared_ptr<const LensList> lenses = nullptr);
    ~PhotoFiles() override;

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override;
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override;
    model::Result<model::Image> readPreview(const model::PhotoId & photo, int32_t preferred_width) override;
    model::Result<model::JpegInfo> readJpegInfo(const std::filesystem::path & jpeg) override;
    model::Result<model::StoredThumbnail> readThumbnail(const std::filesystem::path & file, bool is_raw) override;
    model::Result<model::StoredThumbnail> decodeThumbnail(std::span<const std::byte> jpeg) override;
private:
    model::OpenFile m_open;
    std::unique_ptr<DngSdk> m_dng_sdk;
    std::shared_ptr<const LensList> m_lenses;
};
}
