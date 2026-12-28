#include "look_store.h"

#include <algorithm>
#include <utility>
#include <model/append.h>

namespace rawio
{
LookStore::LookStore(std::vector<StoredLook> looks) : m_looks(std::move(looks))
{
}

std::vector<color::ProfileInfo> LookStore::list(const std::string & camera_model) const
{
    std::vector<color::ProfileInfo> chosen, others;
    for (const StoredLook & look : m_looks)
    {
        if (!std::ranges::contains(look.file->cameras, camera_model))
            continue;
        const bool is_chosen = look.chosen_for.contains(camera_model);
        color::ProfileInfo & info = (is_chosen ? chosen : others).emplace_back(look.info);
        if (look.is_own)
            info.camera_default = false;
        if (look.is_own && !is_chosen)
            info.picture_style.reset();
    }
    model::append(chosen, others);
    return chosen;
}

std::vector<std::vector<std::string>> LookStore::sameCameras() const
{
    std::vector<std::vector<std::string>> result;
    for (const StoredLook & look : m_looks)
        if (!look.is_own && look.file->cameras.size() > 1 && !std::ranges::contains(result, look.file->cameras))
            result.push_back(look.file->cameras);
    return result;
}

std::expected<color::CameraProfile, std::string> LookStore::build(const color::ProfileId & id,
    const color::CameraProfile & calibration) const
{
    const auto look = std::ranges::find(m_looks, id, [](const StoredLook & stored) { return stored.info.id; });
    if (look == m_looks.end())
        return std::unexpected("this profile is not installed");
    return color::makeCameraLookProfile(look->file->look, calibration);
}
}
