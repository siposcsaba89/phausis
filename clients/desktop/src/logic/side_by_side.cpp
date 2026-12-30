#include <logic/side_by_side.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace desktop
{
namespace
{
constexpr Action ALLOWED[] = {"side_by_side", "beside_left", "beside_right", "beside_previous", "beside_next", "beside_zoom", "toggle_map", "take_out",
    "rate_0", "rate_1", "rate_2", "rate_3", "rate_4", "rate_5", "pick", "reject", "unflag", "toggle_pick", "toggle_reject", "menu",
    "open_selected", "show_editor", "show_gallery", "cancel", "dismiss_notice", "show_import", "dismiss_import", "show_export", "dismiss_export", "full_screen", "open_manual", "minimise", "maximise", "close"};
constexpr double BYTES_FOR_PIXEL = 4.0 * 4.0 / 3.0;
constexpr double SHARE_OF_MEMORY = 0.5;
}

bool worksSideBySide(Action action)
{
    return std::ranges::contains(ALLOWED, action);
}

int32_t longestSideFor(uint64_t free_memory, size_t pictures)
{
    return int32_t(std::min(1e6, std::sqrt(double(free_memory) * SHARE_OF_MEMORY / double(pictures) / BYTES_FOR_PIXEL)));
}

uint64_t textureBytes(model::Size picture)
{
    return uint64_t(double(picture.width) * picture.height * BYTES_FOR_PIXEL);
}

void SideBySide::start(std::vector<int> photos, int active)
{
    clear();
    m_photos = std::move(photos);
    if (m_photos.empty())
        return;
    const size_t count = std::min(PLACES, m_photos.size());
    const size_t position = std::min(positionOf(active), m_photos.size() - 1);
    const size_t first = std::min(position, m_photos.size() - count);
    m_shown.assign(m_photos.begin() + ptrdiff_t(first), m_photos.begin() + ptrdiff_t(first + count));
    m_active = position - first;
}

void SideBySide::clear()
{
    m_photos.clear();
    m_shown.clear();
    m_active = 0;
    m_views.reset();
}

size_t SideBySide::positionOf(int photo) const
{
    return size_t(std::ranges::find(m_photos, photo) - m_photos.begin());
}

void SideBySide::choose(size_t place)
{
    if (place < m_shown.size())
        m_active = place;
}

std::optional<int> SideBySide::other(int direction) const
{
    return isOpen() ? otherOf(m_active, direction) : std::nullopt;
}

std::optional<int> SideBySide::otherOf(size_t place, int direction) const
{
    for (int i = int(positionOf(m_shown[place])) + direction; i >= 0 && i < int(m_photos.size()); i += direction)
        if (!std::ranges::contains(m_shown, m_photos[size_t(i)]))
            return m_photos[size_t(i)];
    return std::nullopt;
}

void SideBySide::leadFromOther(size_t place)
{
    for (size_t i = 0; i < m_shown.size(); ++i)
        if (i != place)
            return m_views.lead(i);
}

void SideBySide::exchange(int direction)
{
    const std::optional<int> photo = other(direction);
    if (!photo)
        return;
    leadFromOther(m_active);
    m_shown[m_active] = *photo;
}

void SideBySide::remove(int photo)
{
    const auto shown = std::ranges::find(m_shown, photo);
    if (shown != m_shown.end())
    {
        const size_t place = size_t(shown - m_shown.begin()), active = std::exchange(m_active, place);
        const std::optional<int> next = other(1), instead = next ? next : other(-1);
        m_active = active;
        if (instead)
        {
            leadFromOther(place);
            *shown = *instead;
        }
        else
        {
            m_shown.erase(shown);
            if (m_active > place || m_active == m_shown.size())
                m_active = m_active > 0 ? m_active - 1 : 0;
            m_views.lead(0);
        }
    }
    std::erase(m_photos, photo);
}

bool SideBySide::takeOut()
{
    if (m_photos.size() < 2)
        return false;
    remove(active());
    return true;
}

void SideBySide::drop(const std::function<bool(int)> & is_gone)
{
    for (const int photo : std::vector(m_photos))
        if (is_gone(photo))
            remove(photo);
}
}
