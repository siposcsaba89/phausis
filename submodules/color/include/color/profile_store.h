#pragma once

#include <expected>
#include <optional>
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

    bool operator==(const ProfileInfo &) const = default;
};

/// The list never changes after it is created.
class ProfileStore
{
public:
    virtual ~ProfileStore() = default;

    /// Accepts every model name the camera is sold under.
    virtual std::vector<ProfileInfo> list(const std::string & camera_model) const = 0;
    /// The white balance calibration is taken over from calibration. The error is a message.
    virtual std::expected<CameraProfile, std::string> build(const ProfileId & id, const CameraProfile & calibration) const = 0;
};
}
