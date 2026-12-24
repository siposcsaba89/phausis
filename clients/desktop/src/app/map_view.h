#pragma once

#include <optional>
#include <RmlUi/Core/Element.h>
#include "app/photo_element.h"
#include "logic/picture_place.h"

namespace desktop
{
/// Draws the small whole photo and the frame around the visible part.
class MapView
{
public:
    struct Content
    {
        PixelRect place; /// on the canvas
        PixelRect visible; /// on the canvas
        PictureOutline picture; /// relative to the place
        model::Size pixels; /// of the small picture. Empty: the picture on the screen is the whole photo already

        bool operator==(const Content &) const = default;
    };

    /// The textures stay the same objects for all pictures.
    MapView(Rml::Element & map, const gpu::UiTexture & small, const gpu::UiTexture & photo);

    /// Nothing hides it.
    void show(const std::optional<Content> & content);
private:
    Rml::Element & m_map;
    Rml::Element & m_frame;
    PhotoElement & m_picture;
    const gpu::UiTexture & m_small;
    const gpu::UiTexture & m_photo;
    std::optional<Content> m_content;
    bool m_uses_photo = false;
};
}
