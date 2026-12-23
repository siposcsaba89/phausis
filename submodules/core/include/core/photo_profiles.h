#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>
#include <color/profile_store.h>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>

namespace core
{
/// Calculated from the photo, so the same name can mean another profile for another photo.
inline const color::ProfileId APPROXIMATE_PROFILE{"approximate", 1};

/// The profiles one photo can use: its own and those of the store for its camera.
class PhotoProfiles
{
public:
    using Profile = std::shared_ptr<const color::CameraProfile>;

    PhotoProfiles(std::shared_ptr<const model::PhotoInfo> info, std::shared_ptr<const color::ProfileStore> store);

    const std::vector<color::ProfileInfo> & list() const;
    const color::ProfileId & defaultId() const;
    /// Returns the same object on every call.
    model::Result<Profile> find(const color::ProfileId & id) const;
    /// The default profile takes the place of a missing one.
    Profile findOrDefault(const color::ProfileId & id) const;
    /// Turns "as shot" into numbers.
    color::ColorTemperature whiteBalance(const model::EditState & state) const;
private:
    void addToList(color::ProfileInfo info);
    bool isListed(const color::ProfileId & id) const;
    color::ProfileId chooseDefault() const;
    model::Result<Profile> load(const color::ProfileId & id) const;

    std::shared_ptr<const model::PhotoInfo> m_info;
    std::shared_ptr<const color::ProfileStore> m_store;
    std::vector<color::ProfileId> m_own_ids;
    std::vector<color::ProfileInfo> m_list;
    mutable std::map<std::string, model::Result<Profile>> m_loaded;
    color::ProfileId m_default;
};

bool isUsable(const color::CameraProfile & profile);
}
