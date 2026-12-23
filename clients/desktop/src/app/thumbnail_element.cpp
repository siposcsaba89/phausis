#include "app/thumbnail_element.h"

#include <algorithm>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
RMLUI_RTTI_Define(ThumbnailElement)

void ThumbnailElement::show(Rml::Texture texture, const model::Rect & part, model::Size size)
{
    m_texture = texture;
    m_part = part;
    m_size = size;
    m_outdated = true;
}

void ThumbnailElement::clear()
{
    m_texture = {};
}

void ThumbnailElement::OnResize()
{
    m_outdated = true;
}

void ThumbnailElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void ThumbnailElement::OnRender()
{
    if (!m_texture)
        return;
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const Rml::Vector2f box = GetBox().GetSize();
        const Rml::Vector2f picture(float(m_size.width), float(m_size.height));
        const Rml::Vector2f size = (picture * std::min(box.x / picture.x, box.y / picture.y)).Round();
        const auto colour = Rml::Colourb(255, 255, 255).ToPremultiplied(GetComputedValues().opacity());
        Rml::MeshUtilities::GenerateQuad(mesh, ((box - size) * 0.5f).Round(), size, colour, {m_part.x, m_part.y},
            {m_part.x + m_part.width, m_part.y + m_part.height});
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round(), m_texture);
}
}
