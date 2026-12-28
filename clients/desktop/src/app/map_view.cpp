#include "app/map_view.h"

#include <algorithm>
#include <cmath>

namespace desktop
{
namespace
{
constexpr int MOST_POINTS = 5;

void put(Rml::Element & element, const PixelRect & place)
{
    const auto set = [&](Rml::PropertyId id, float value) { element.SetProperty(id, Rml::Property(value, Rml::Unit::PX)); };
    set(Rml::PropertyId::Left, place.x);
    set(Rml::PropertyId::Top, place.y);
    set(Rml::PropertyId::Width, place.width);
    set(Rml::PropertyId::Height, place.height);
}
}

MapView::MapView(Rml::Element & map) :
    m_map(map), m_frame(*map.QuerySelector(".visible")),
    m_picture(*rmlui_dynamic_cast<PhotoElement *>(map.QuerySelector("photo")))
{
}

void MapView::show(const std::optional<Content> & content)
{
    if (content == m_content)
        return;
    m_content = content;
    m_map.SetClass("shown", content.has_value());
    if (!content)
        return;
    if (content->texture && m_texture != content->texture)
    {
        m_texture = content->texture;
        m_picture.attach(*m_texture, *m_texture);
    }
    const float smaller = float(content->pixels.width) / content->place.width;
    m_picture.average(std::clamp(int(std::lround(smaller * 0.5f)), 1, MOST_POINTS), {1.0f / content->place.width, 1.0f / content->place.height});
    put(m_map, content->place);
    put(m_frame, {content->visible.x - content->place.x, content->visible.y - content->place.y, content->visible.width,
        content->visible.height});
    m_picture.place(content->picture);
}
}
