#pragma once

#include <compare>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <Eigen/Dense>
#include <color/gain_map.h>
#include <color/geometry.h>
#include <color/lens.h>
#include <color/profile.h>
#include <color/sensor.h>
#include "model/error.h"
#include "model/image.h"
#include "model/metadata.h"

namespace model
{
struct PhotoId
{
    std::filesystem::path path; /// full real path

    auto operator<=>(const PhotoId &) const = default;
};

struct SensorInfo
{
    Size size;
    color::MosaicInfo mosaic;
    color::LinearizationInfo linearization;
    std::optional<float> pixel_pitch; /// in micrometres, if the size of the sensor is known
};

/// The variance of a value x, from black to white as 0 to 1, is scale * x + offset.
struct SensorNoise
{
    float scale = 0.0f;
    float offset = 0.0f;
};

enum class LensDataSource
{
    File, /// the photo itself says it
    LensList, /// known for this lens
    Measured /// on the edges in the photo
};

/// How the lens can be corrected. Empty where nothing is known.
struct LensInfo
{
    std::optional<color::Distortion> distortion;
    LensDataSource distortion_source = LensDataSource::File;
    std::optional<color::Fringes> fringes;
    LensDataSource fringes_source = LensDataSource::File;
    std::optional<color::Vignetting> vignetting;
    LensDataSource vignetting_source = LensDataSource::File;
};

enum class PreviewColours
{
    Srgb,
    AdobeRgb
};

struct PhotoInfo
{
    std::optional<Eigen::Vector3f> as_shot_neutral; /// camera colour of white, the temperature depends on the profile
    /// Never empty. Each has two colour matrices and two temperatures. The first one calibrates camera looks.
    std::vector<color::CameraProfile> own_profiles;
    bool own_profile_is_approximate = false; /// built from the photo's data instead of read from it
    bool colours_are_approximate = false; /// those of the own profile are a guess, or fitted to pictures of the camera
    float gain = 1.0f;
    float shadow_scale = 1.0f;
    color::Orientation orientation = color::Orientation::Normal;
    SensorInfo sensor;
    std::optional<SensorNoise> noise; /// if the file tells it
    LensInfo lens;
    std::optional<color::GainMap> gains; /// that the file asks for
    std::shared_ptr<const color::GainTable> gain_table; /// the brightness of areas as the file asks for it, can be null
    std::vector<std::string> not_applied; /// names of necessary corrections in the file that PixelLight cannot apply
    Metadata metadata;
    bool has_camera_previews = false; /// the pictures in the file are those of the camera, not of a converter
    std::optional<PreviewColours> preview_colours; /// of these pictures, if the file tells it
    bool is_finished = false; /// a JPEG, which is shown as it is and has no sensor data
};

/// ".jpg" or ".jpeg" in any case.
inline bool isJpegName(const std::filesystem::path & name)
{
    std::filesystem::path::string_type extension = name.extension().native();
    for (auto & c : extension)
        if (c >= 'A' && c <= 'Z')
            c = std::filesystem::path::value_type(c - 'A' + 'a');
    return extension == std::filesystem::path(".jpg").native() || extension == std::filesystem::path(".jpeg").native();
}

/// What the EXIF of a JPEG file says. Empty where it says nothing.
struct JpegInfo
{
    Metadata metadata; /// only the camera and the capture time
    std::string software;
};

/// A small picture that a file or a camera has ready.
struct StoredThumbnail
{
    Image image; /// as the sensor saw it
    color::Orientation orientation = color::Orientation::Normal;
};

/// Reads files. Calls block, so they belong on a worker.
class PhotoSource
{
public:
    virtual ~PhotoSource() = default;

    virtual Result<PhotoInfo> readInfo(const PhotoId & photo) = 0;
    /// Packed samples in the size and data format of PhotoInfo::sensor.
    virtual Result<std::vector<std::byte>> readSensorData(const PhotoId & photo) = 0;
    /// The smallest embedded preview wider than preferred_width, otherwise the largest one. It can be reduced,
    /// but stays wider than that. A JPEG file is its own preview, in sRGB.
    virtual Result<Image> readPreview(const PhotoId & photo, int32_t preferred_width) = 0;
    /// Of a file of its own, not of a preview in a photo.
    virtual Result<JpegInfo> readJpegInfo(const std::filesystem::path &)
    {
        return std::unexpected(Error{ErrorCode::Unsupported, "JPEG files cannot be read"});
    }
    /// The smallest one with a useful size, read with as little of the file as possible. Of a raw file or a JPEG.
    virtual Result<StoredThumbnail> readThumbnail(const std::filesystem::path & /*file*/, bool /*is_raw*/)
    {
        return std::unexpected(Error{ErrorCode::Unsupported, "thumbnails cannot be read"});
    }
    /// A JPEG that did not come from a file.
    virtual Result<StoredThumbnail> decodeThumbnail(std::span<const std::byte>)
    {
        return std::unexpected(Error{ErrorCode::Unsupported, "thumbnails cannot be read"});
    }
};
}
