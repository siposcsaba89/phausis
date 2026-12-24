#include "logic/photo_counts.h"

#include "logic/picture_requests.h"

namespace desktop
{
namespace
{
constexpr std::string_view WHOLE_PHOTO = "whole_photo";
constexpr std::string_view VISIBLE_PART = "visible_part";
}

std::string_view nameOf(CountedArea area)
{
    return area == CountedArea::WholePhoto ? WHOLE_PHOTO : VISIBLE_PART;
}

std::optional<CountedArea> findCountedArea(std::string_view name)
{
    if (name == WHOLE_PHOTO)
        return CountedArea::WholePhoto;
    return name == VISIBLE_PART ? std::optional(CountedArea::VisiblePart) : std::nullopt;
}

CountedArea PhotoCounts::area() const
{
    return m_area;
}

void PhotoCounts::setArea(CountedArea area)
{
    m_area = area;
}

void PhotoCounts::toggleArea()
{
    m_area = m_area == CountedArea::WholePhoto ? CountedArea::VisiblePart : CountedArea::WholePhoto;
}

void PhotoCounts::clear()
{
    m_visible.reset();
    m_whole.reset();
    m_whole_look.reset();
}

void PhotoCounts::addShown(const model::RenderRequest & picture, const std::optional<model::RenderStatistics> & counts)
{
    m_visible = counts;
    if (!counts || picture.region != model::Rect() || (m_whole_source == Source::Small && isCounted(picture)))
        return;
    m_whole = counts;
    m_whole_look = picture;
    m_whole_source = Source::Shown;
}

void PhotoCounts::addSmall(const model::RenderRequest & picture, const model::RenderStatistics & counts, bool is_rough)
{
    if (isCounted(picture) && (is_rough || m_whole_source != Source::Rough))
        return;
    m_whole = counts;
    m_whole_look = picture;
    m_whole_source = is_rough ? Source::Rough : Source::Small;
}

bool PhotoCounts::needsWhole(const model::RenderRequest & look, bool rough_is_enough) const
{
    return m_area == CountedArea::WholePhoto && (!isCounted(look) || (m_whole_source == Source::Rough && !rough_is_enough));
}

const std::optional<model::RenderStatistics> & PhotoCounts::current() const
{
    return m_area == CountedArea::WholePhoto ? m_whole : m_visible;
}

bool PhotoCounts::isCounted(const model::RenderRequest & look) const
{
    return m_whole_look && haveSameLook(*m_whole_look, look);
}
}
