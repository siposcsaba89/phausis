#pragma once

#include <compare>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <Eigen/Dense>
#include <color/geometry.h>
#include <color/profile.h>
#include <color/sensor.h>
#include "model/error.h"
#include "model/image.h"

namespace model
{
struct PhotoId
{
    std::filesystem::path path; /// full real path

    auto operator<=>(const PhotoId &) const = default;
};

struct Metadata
{
    std::string make;
    std::string model;
    std::optional<std::string> picture_style;
    std::string lens;
};

struct SensorInfo
{
    Size size;
    color::MosaicInfo mosaic;
    color::LinearizationInfo linearization;
};

struct PhotoInfo
{
    std::optional<Eigen::Vector3f> as_shot_neutral; /// camera colour of white, the temperature depends on the profile
    /// Never empty. Each has two colour matrices and two temperatures. The first one calibrates camera looks.
    std::vector<color::CameraProfile> own_profiles;
    bool own_profile_is_approximate = false; /// built from the photo's data instead of read from it
    float gain = 1.0f;
    float shadow_scale = 1.0f;
    color::Orientation orientation = color::Orientation::Normal;
    SensorInfo sensor;
    Metadata metadata;
};

/// Reads files. Calls block, so they belong on a worker.
class PhotoSource
{
public:
    virtual ~PhotoSource() = default;

    virtual Result<PhotoInfo> readInfo(const PhotoId & photo) = 0;
    /// Packed samples in the size and data format of PhotoInfo::sensor.
    virtual Result<std::vector<std::byte>> readSensorData(const PhotoId & photo) = 0;
    /// The smallest embedded preview wider than preferred_width, otherwise the largest one.
    virtual Result<Image> readPreview(const PhotoId & photo, int32_t preferred_width) = 0;
};
}
