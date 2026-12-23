#include "app/photo_element.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
RMLUI_RTTI_Define(PhotoElement)

void PhotoElement::attach(const gpu::UiTexture & texture)
{
    m_texture = GetRenderManager()->MakeCallbackTexture([&texture](const Rml::CallbackTextureInterface & target) {
        target.SetTextureHandle(Rml::TextureHandle(&texture), {1, 1});
        return true;
    });
}

void PhotoElement::place(PictureOutline outline)
{
    if (m_outline == outline)
        return;
    m_outline = std::move(outline);
    m_outdated = true;
}

Rml::Vector2f PhotoElement::position()
{
    return GetAbsoluteOffset(Rml::BoxArea::Content).Round();
}

void PhotoElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void PhotoElement::OnRender()
{
    if (m_outline.empty() || !m_texture)
        return;
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const auto colour = Rml::Colourb(255, 255, 255).ToPremultiplied(GetComputedValues().opacity());
        for (const PicturePoint & point : m_outline)
            mesh.vertices.push_back({{point.canvas.x, point.canvas.y}, colour, {point.texture.x, point.texture.y}});
        for (int i = 2; i < int(m_outline.size()); ++i)
            mesh.indices.insert(mesh.indices.end(), {0, i - 1, i});
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(position(), m_texture);
}
}
