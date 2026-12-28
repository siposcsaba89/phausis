#include <app/photo_map.h>

#include <logic/picture_place.h>

namespace desktop
{
void PhotoMap::attach(Rml::Element & map)
{
    m_view.emplace(map);
    m_thumbnail = rmlui_dynamic_cast<ThumbnailElement *>(map.QuerySelector("thumbnail"));
}

void PhotoMap::detach()
{
    m_view.reset();
    m_thumbnail = nullptr;
}

void PhotoMap::hide()
{
    if (!m_view)
        return;
    m_view->show(std::nullopt);
    m_thumbnail->clear();
}

void PhotoMap::show(const OverviewMap & map, const ShownPhoto & photo)
{
    const std::optional<PixelRect> place = map.place();
    if (!place)
        return hide();
    const std::optional<ShownPhoto::Whole> whole = photo.whole();
    if (whole)
        m_thumbnail->clear();
    else
        photo.showThumbnail(*m_thumbnail);
    m_view->show(MapView::Content{*place, map.frame(), whole ? outlineOf({0.0f, 0.0f, place->width, place->height}) : PictureOutline(),
        whole ? whole->texture : nullptr, whole ? whole->pixels : model::Size()});
}
}
