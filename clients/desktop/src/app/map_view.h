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
        const gpu::UiTexture * texture = nullptr; /// stays the same object for all pictures. Null: the owner shows the picture
        model::Size pixels; /// of a texture without smaller levels, otherwise empty

        bool operator==(const Content &) const = default;
    };

    explicit MapView(Rml::Element & map);

    /// Nothing hides it.
    void show(const std::optional<Content> & content);
private:
    Rml::Element & m_map;
    Rml::Element & m_frame;
    PhotoElement & m_picture;
    const gpu::UiTexture * m_texture = nullptr;
    std::optional<Content> m_content;
};
}
