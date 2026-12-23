#include "photo_data.h"

#include "exceptions.h"

namespace core
{
model::Result<PhotoData> readPhotoData(model::PhotoSource & photos, const std::filesystem::path & file, bool is_raw)
{
    return withoutExceptions([&] {
        return is_raw ? photos.readInfo({file}).transform([](const model::PhotoInfo & info) { return info.metadata; }) :
            photos.readJpegInfo(file).transform([](const model::JpegInfo & info) { return info.metadata; });
    }).transform([](const model::Metadata & data) {
        return PhotoData{data.capture_time.transform([](const model::CaptureTime & time) { return time.local; }), data.model};
    });
}
}
