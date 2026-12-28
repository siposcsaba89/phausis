#include "rawio/photo_files.h"

#include "dng_photo.h"
#include "dng_sdk.h"
#include "exif_reader.h"
#include "failure.h"
#include "jpeg.h"
#include "jpeg_photo.h"
#include "native_photo.h"

namespace rawio
{
namespace
{
/// The thumbnails of the cameras are 160 pixels wide.
const int32_t BELOW_THUMBNAIL = 159;

template <typename Native, typename Dng>
auto readPhoto(const model::OpenFile & open, const model::PhotoId & photo, const DngSdk & sdk, Native native, Dng dng)
{
    return guarded(photo.path, [&] {
        const auto file = openForReading(open, photo.path);
        if (auto raw = openNative(*file))
            return native(*raw);
        if (!sdk.isRunning())
            throw Failure(model::ErrorCode::Unsupported, "the library for DNG files could not be started");
        return dng(*file);
    });
}
}

PhotoFiles::PhotoFiles(model::OpenFile open, std::shared_ptr<const LensList> lenses) :
    m_open(std::move(open)), m_dng_sdk(std::make_unique<DngSdk>()), m_lenses(std::move(lenses))
{
}
PhotoFiles::~PhotoFiles() = default;

model::Result<model::PhotoInfo> PhotoFiles::readInfo(const model::PhotoId & photo)
{
    if (model::isJpegName(photo.path))
        return guarded(photo.path, [&] { return jpegInfo(*openForReading(m_open, photo.path)); });
    model::Result<model::PhotoInfo> info = readPhoto(m_open, photo, *m_dng_sdk, nativeInfo, dngInfo);
    if (!info || !m_lenses)
        return info;
    const color::Rect2i & area = info->sensor.linearization.active_area;
    const model::LensInfo known = m_lenses->find(info->metadata, {area.w, area.h});
    info->sensor.pixel_pitch = m_lenses->pixelPitch(info->metadata, {area.w, area.h});
    if (!info->lens.distortion)
    {
        info->lens.distortion = known.distortion;
        info->lens.distortion_source = known.distortion_source;
    }
    if (!info->lens.fringes)
    {
        info->lens.fringes = known.fringes;
        info->lens.fringes_source = known.fringes_source;
    }
    if (!info->lens.vignetting && !info->gains)
    {
        info->lens.vignetting = known.vignetting;
        info->lens.vignetting_source = known.vignetting_source;
    }
    return info;
}

model::Result<std::vector<std::byte>> PhotoFiles::readSensorData(const model::PhotoId & photo)
{
    return readPhoto(m_open, photo, *m_dng_sdk, nativeSamples, dngSamples);
}

model::Result<model::Image> PhotoFiles::readPreview(const model::PhotoId & photo, int32_t preferred_width)
{
    if (model::isJpegName(photo.path))
        return guarded(photo.path, [&] { return jpegPicture(*openForReading(m_open, photo.path), preferred_width); });
    return readPhoto(m_open, photo, *m_dng_sdk,
        [&](rawdecode::RawFile & raw) { return nativePreview(raw, preferred_width); },
        [&](const model::FileReader & file) { return dngPreview(file, preferred_width); });
}

model::Result<model::JpegInfo> PhotoFiles::readJpegInfo(const std::filesystem::path & jpeg)
{
    return guarded(jpeg, [&] { return rawio::readJpegInfo(*openForReading(m_open, jpeg)); });
}

model::Result<model::StoredThumbnail> PhotoFiles::readThumbnail(const std::filesystem::path & file, bool is_raw)
{
    if (is_raw)
        return readPhoto(m_open, {file}, *m_dng_sdk,
            [](rawdecode::RawFile & raw) {
                return model::StoredThumbnail{nativePreview(raw, BELOW_THUMBNAIL), nativeOrientation(raw)};
            },
            [](const model::FileReader & dng) { return dngThumbnail(dng, BELOW_THUMBNAIL); });
    return guarded(file, [&] {
        const auto jpeg = openForReading(m_open, file);
        const JpegThumbnail stored = readJpegThumbnail(*jpeg);
        return model::StoredThumbnail{decodeJpeg(stored.jpeg, BELOW_THUMBNAIL), stored.orientation};
    });
}

model::Result<model::StoredThumbnail> PhotoFiles::decodeThumbnail(std::span<const std::byte> jpeg)
{
    return guarded({}, [&] {
        return model::StoredThumbnail{decodeJpeg({reinterpret_cast<const uint8_t *>(jpeg.data()), jpeg.size()}, BELOW_THUMBNAIL)};
    });
}
}
