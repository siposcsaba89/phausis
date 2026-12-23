#include "rawio/photo_files.h"

#include "dng_photo.h"
#include "dng_sdk.h"
#include "exif_reader.h"
#include "failure.h"
#include "native_photo.h"

namespace rawio
{
namespace
{
template <typename Native, typename Dng>
auto readPhoto(const model::PhotoId & photo, const DngSdk & sdk, Native native, Dng dng)
{
    return guarded(photo.path, [&] {
        FilePtr file = openForReading(photo.path);
        if (auto raw = openNative(photo.path))
            return native(*raw);
        if (!sdk.isRunning())
            throw Failure(model::ErrorCode::Unsupported, "the library for DNG files could not be started");
        return dng(std::move(file));
    });
}
}

PhotoFiles::PhotoFiles() : m_dng_sdk(std::make_unique<DngSdk>()) {}
PhotoFiles::~PhotoFiles() = default;

model::Result<model::PhotoInfo> PhotoFiles::readInfo(const model::PhotoId & photo)
{
    return readPhoto(photo, *m_dng_sdk, nativeInfo, dngInfo);
}

model::Result<std::vector<std::byte>> PhotoFiles::readSensorData(const model::PhotoId & photo)
{
    return readPhoto(photo, *m_dng_sdk, nativeSamples, dngSamples);
}

model::Result<model::Image> PhotoFiles::readPreview(const model::PhotoId & photo, int32_t preferred_width)
{
    return readPhoto(photo, *m_dng_sdk,
        [&](rawdecode::RawFile & raw) { return nativePreview(raw, preferred_width); },
        [&](FilePtr file) { return dngPreview(std::move(file), preferred_width); });
}

model::Result<model::JpegInfo> PhotoFiles::readJpegInfo(const std::filesystem::path & jpeg)
{
    return guarded(jpeg, [&] { return rawio::readJpegInfo(*openForReading(jpeg)); });
}
}
