#pragma once

#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "color/profile.h"

namespace color
{
struct ProfileInfo
{
    ProfileId id;
    std::string label;
    std::optional<std::string> picture_style;
    bool provisional = false;
    bool camera_default = false;
    bool is_natural = false; /// as in CameraProfile

    bool operator==(const ProfileInfo &) const = default;
};

/// The list never changes after it is created.
class ProfileStore
{
public:
    virtual ~ProfileStore() = default;

    /// Accepts every model name the camera is sold under.
    virtual std::vector<ProfileInfo> list(const std::string & camera_model) const = 0;
    /// For each camera that is sold under several names all of them.
    virtual std::vector<std::vector<std::string>> sameCameras() const { return {}; }
    /// The white balance calibration is taken over from calibration. The error is a message.
    virtual std::expected<CameraProfile, std::string> build(const ProfileId & id, const CameraProfile & calibration) const = 0;
};

/// The one an unedited photo starts with: the first for its picture style or else the first default of the camera, each in its
/// newest version that is usable. Null when there is none.
const ProfileInfo * findStartProfile(std::span<const ProfileInfo> profiles, const std::optional<std::string> & picture_style,
    const std::function<bool(const ProfileInfo &)> & is_usable = {});
}
