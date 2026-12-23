#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Texture.h>
#include <model/image.h>

namespace desktop
{
/// <thumbnail/>: a part of a texture, as large as it fits into the element.
class ThumbnailElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(ThumbnailElement, Rml::Element)

    using Rml::Element::Element;

    /// The part is 0 to 1 of the texture, the size is the one of the picture.
    void show(Rml::Texture texture, const model::Rect & part, model::Size size);
    void clear();
protected:
    void OnRender() override;
    void OnResize() override;
    void OnPropertyChange(const Rml::PropertyIdSet & changed) override;
private:
    Rml::Texture m_texture;
    model::Rect m_part;
    model::Size m_size;
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
