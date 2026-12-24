#include "app/resting_photo.h"

#include <utility>

namespace desktop
{
namespace
{
constexpr std::chrono::seconds PAUSE{120};
constexpr std::chrono::seconds SHORT_PAUSE{20};
}

RestingPhoto::RestingPhoto(std::shared_ptr<model::Renderer> renderer) : m_renderer(std::move(renderer))
{
}

bool RestingPhoto::update(bool is_resting)
{
    const core::Time now = std::chrono::steady_clock::now();
    if (!is_resting)
    {
        m_since.reset();
        m_is_released = false;
    }
    else if (!m_since)
        m_since = now;
    const std::optional<core::Time> due = nextDeadline();
    if (!due || now < *due)
        return false;
    m_renderer->releasePhotos();
    m_is_released = true;
    return true;
}

std::optional<core::Time> RestingPhoto::nextDeadline() const
{
    if (!m_since || m_is_released)
        return std::nullopt;
    return *m_since + (m_renderer->hasLittleMemory() ? SHORT_PAUSE : PAUSE);
}
}
