#include "color/profile_store.h"

namespace color
{
namespace
{
const ProfileInfo * findNewest(std::span<const ProfileInfo> profiles, const std::function<bool(const ProfileInfo &)> & matches,
    const std::function<bool(const ProfileInfo &)> & is_usable)
{
    const ProfileInfo * best = nullptr;
    for (const ProfileInfo & profile : profiles)
    {
        const bool is_better = !best || (profile.id.name == best->id.name && profile.id.version > best->id.version);
        if (matches(profile) && is_better && (!is_usable || is_usable(profile)))
            best = &profile;
    }
    return best;
}
}

const ProfileInfo * findStartProfile(std::span<const ProfileInfo> profiles, const std::optional<std::string> & picture_style,
    const std::function<bool(const ProfileInfo &)> & is_usable)
{
    if (picture_style)
        if (const auto * match = findNewest(profiles, [&](const auto & p) { return p.picture_style == picture_style; }, is_usable))
            return match;
    return findNewest(profiles, [](const auto & p) { return p.camera_default; }, is_usable);
}
}
