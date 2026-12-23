#pragma once

#include <memory>
#include <model/photo.h>

namespace rawio
{
class DngSdk;

/// CR2, ARW and ORF files through rawdecode, DNG files through the DNG SDK. Several threads can use one object.
class PhotoFiles : public model::PhotoSource
{
public:
    PhotoFiles();
    ~PhotoFiles() override;

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override;
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override;
    model::Result<model::Image> readPreview(const model::PhotoId & photo, int32_t preferred_width) override;
    model::Result<model::JpegInfo> readJpegInfo(const std::filesystem::path & jpeg) override;
private:
    std::unique_ptr<DngSdk> m_dng_sdk;
};
}
