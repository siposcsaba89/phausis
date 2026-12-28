#pragma once

#include <optional>
#include <RmlUi/Core/Element.h>
#include <app/map_view.h>
#include <app/shown_photo.h>
#include <app/thumbnail_element.h>
#include <logic/overview_map.h>

namespace desktop
{
/// The small map over a shown photo. It uses the pictures that are there already, and the thumbnail until then.
class PhotoMap
{
public:
    static constexpr float BOTTOM = 12.0f; /// dp to the lower edge of the photo area

    /// The element has a thumbnail, a photo and the frame.
    void attach(Rml::Element & map);
    /// The elements are gone.
    void detach();
    /// Where the map is and when it is visible is up to the logic class.
    void show(const OverviewMap & map, const ShownPhoto & photo);
    void hide();
private:
    std::optional<MapView> m_view;
    ThumbnailElement * m_thumbnail = nullptr;
};
}
