#include "jpeg_photo.h"

#include <optional>
#include <utility>
#include <vector>
#include "exif_reader.h"
#include "rawio/icc_reader.h"
#include "jpeg.h"

namespace rawio
{
namespace
{
/// Nothing is calculated with it, but every photo has one.
color::CameraProfile neutralProfile()
{
    color::CameraProfile profile;
    profile.name = "JPEG";
    profile.calibration_temperatures.assign(2, 6504.0f);
    for (auto * matrices : {&profile.T_ColorMatrices, &profile.T_ForwardMatrices, &profile.T_CameraCalibrations})
        matrices->assign(2, Eigen::Matrix3f::Identity());
    profile.T_AB = Eigen::Matrix3f::Identity();
    profile.total_baseline_exposure = 0.0f;
    return profile;
}
}

model::PhotoInfo jpegInfo(const model::FileReader & file)
{
    JpegHeader header = readJpegHeader(file);
    model::PhotoInfo info;
    info.is_finished = true;
    info.own_profiles.push_back(neutralProfile());
    info.orientation = header.orientation;
    info.sensor.size = header.size;
    info.sensor.linearization.active_area = color::Rect2i(0, 0, header.size.width, header.size.height);
    info.metadata = std::move(header.metadata);
    return info;
}

model::Image jpegPicture(const model::FileReader & file, int32_t preferred_width)
{
    const bool is_adobe_rgb = readJpegHeader(file).is_adobe_rgb;
    std::vector<uint8_t> icc;
    model::Image image = decodeJpeg(readAll(file), preferred_width, &icc);
    if (const auto profile = icc.empty() && is_adobe_rgb ? std::optional(adobeRgb()) : parseRgbProfile(icc))
        convertToSrgb(image, *profile);
    return image;
}
}
