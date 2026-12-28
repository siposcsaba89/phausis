#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <model/photo.h>

namespace rawio
{
/// The lens data of the Lensfun project, read from its XML files when it is needed for the first time. Several threads
/// can use one object. Files that are missing or damaged are left out.
class LensList
{
public:
    explicit LensList(std::filesystem::path folder);

    /// Reads the files unless that has been done. For a thread that has time for it, before a photo needs them.
    void prepare() const;
    /// What is known about the lens of a photo. The size is of the active area of the sensor.
    model::LensInfo find(const model::Metadata & metadata, const Eigen::Vector2i & sensor_size) const;
    /// Of the camera, in micrometres.
    std::optional<float> pixelPitch(const model::Metadata & metadata, const Eigen::Vector2i & sensor_size) const;
private:
    struct Setting /// of the zoom
    {
        double focal_length = 0.0;
        std::vector<color::RadialScale> scales; /// one of the distortion, or of red and blue
    };
    struct Shade /// how much light is left with these settings
    {
        double focal_length = 0.0;
        double aperture = 0.0;
        double distance = 0.0; /// to the subject, in metres
        color::RadialScale light;
    };
    struct Calibration
    {
        double crop_factor = 1.0;
        double aspect_ratio = 1.5;
        std::vector<Setting> distortion;
        std::vector<Setting> fringes;
        std::vector<Shade> vignetting;

        std::optional<color::RadialScale> lightAt(double focal_length, double aperture) const;
    };

    void read() const;
    void readFile(const std::filesystem::path & file) const;

    std::filesystem::path m_folder;
    mutable std::once_flag m_once;
    mutable std::map<std::string, double> m_cameras; /// crop factors
    mutable std::multimap<std::string, Calibration> m_lenses;
};
}
