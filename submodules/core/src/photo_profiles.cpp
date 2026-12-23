#include "core/photo_profiles.h"

#include <algorithm>
#include <format>
#include <utility>

namespace core
{
bool isUsable(const color::CameraProfile & profile)
{
    return profile.T_ColorMatrices.size() >= 2 && profile.calibration_temperatures.size() >= 2;
}

PhotoProfiles::PhotoProfiles(std::shared_ptr<const model::PhotoInfo> info,
    std::shared_ptr<const color::ProfileStore> store) :
    m_info(std::move(info)), m_store(std::move(store))
{
    for (const color::CameraProfile & profile : m_info->own_profiles)
    {
        const bool approximate = m_info->own_profile_is_approximate && m_own_ids.empty();
        m_own_ids.push_back(approximate ? APPROXIMATE_PROFILE : color::contentId(profile));
        addToList({m_own_ids.back(), profile.name, std::nullopt, m_info->own_profile_is_approximate, false});
    }
    for (color::ProfileInfo & profile : m_store->list(m_info->metadata.model))
        addToList(std::move(profile));
    m_default = chooseDefault();
}

const std::vector<color::ProfileInfo> & PhotoProfiles::list() const
{
    return m_list;
}

const color::ProfileId & PhotoProfiles::defaultId() const
{
    return m_default;
}

model::Result<PhotoProfiles::Profile> PhotoProfiles::find(const color::ProfileId & id) const
{
    const std::string key = color::toString(id);
    auto it = m_loaded.find(key);
    if (it == m_loaded.end())
        it = m_loaded.emplace(key, load(id)).first;
    return it->second;
}

PhotoProfiles::Profile PhotoProfiles::findOrDefault(const color::ProfileId & id) const
{
    const auto profile = find(id);
    return profile ? *profile : find(m_default).value();
}

color::ColorTemperature PhotoProfiles::whiteBalance(const model::EditState & state) const
{
    if (const auto & custom = state.white_balance.custom)
        return {custom->temperature, custom->tint};
    return color::asShotWhiteBalance(m_info->as_shot_neutral, *findOrDefault(state.profile));
}

void PhotoProfiles::addToList(color::ProfileInfo info)
{
    if (!isListed(info.id))
        m_list.push_back(std::move(info));
}

bool PhotoProfiles::isListed(const color::ProfileId & id) const
{
    return std::ranges::contains(m_list, id, &color::ProfileInfo::id);
}

color::ProfileId PhotoProfiles::chooseDefault() const
{
    if (!m_info->own_profile_is_approximate)
        return m_own_ids.front();

    const auto newest = [&](const auto & matches) {
        const color::ProfileInfo * best = nullptr;
        for (const color::ProfileInfo & profile : m_list)
        {
            const bool better = !best || (profile.id.name == best->id.name && profile.id.version > best->id.version);
            if (matches(profile) && better && find(profile.id))
                best = &profile;
        }
        return best;
    };
    const auto & style = m_info->metadata.picture_style;
    if (style)
        if (const auto * match = newest([&](const color::ProfileInfo & p) { return p.picture_style == style; }))
            return match->id;
    if (const auto * match = newest([](const color::ProfileInfo & p) { return p.camera_default; }))
        return match->id;
    return m_own_ids.front();
}

model::Result<PhotoProfiles::Profile> PhotoProfiles::load(const color::ProfileId & id) const
{
    const auto missing = [&](const std::string & reason) {
        return std::unexpected(model::Error{model::ErrorCode::ProfileMissing,
            std::format("profile {}: {}", color::toString(id), reason)});
    };
    const auto own = std::ranges::find(m_own_ids, id);
    if (own != m_own_ids.end())
        return Profile(m_info, &m_info->own_profiles[own - m_own_ids.begin()]);
    if (!isListed(id))
        return missing("not available for this photo");
    auto built = m_store->build(id, m_info->own_profiles.front());
    if (!built)
        return missing(built.error());
    if (!isUsable(*built))
        return missing("incomplete");
    return std::make_shared<const color::CameraProfile>(std::move(*built));
}
}
