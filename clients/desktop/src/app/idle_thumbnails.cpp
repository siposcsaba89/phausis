#include "app/idle_thumbnails.h"

#include <SDL3/SDL_power.h>

namespace desktop
{
namespace
{
constexpr std::chrono::seconds PAUSE{2};
constexpr std::chrono::seconds POWER_PAUSE{10}; /// the system does not tell when the cable is pulled out

bool hasPowerCable()
{
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, nullptr);
    return state == SDL_POWERSTATE_NO_BATTERY || state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
}
}

IdleThumbnails::IdleThumbnails(Gallery & gallery) : m_gallery(gallery)
{
}

void IdleThumbnails::pause()
{
    m_gallery.prepareThumbnails(false);
    m_next.reset();
}

void IdleThumbnails::update(bool is_allowed)
{
    if (!is_allowed || m_gallery.isListing())
        return pause();
    if (m_gallery.isPrepared())
        return m_next.reset();
    const core::Time now = std::chrono::steady_clock::now();
    if (!m_next)
        m_next = now + PAUSE;
    if (*m_next > now)
        return;
    const bool has_power = hasPowerCable();
    m_gallery.prepareThumbnails(has_power);
    m_next = has_power ? now + POWER_PAUSE : core::Time::max();
}

std::optional<core::Time> IdleThumbnails::nextDeadline() const
{
    return m_next == core::Time::max() ? std::nullopt : m_next;
}
}
