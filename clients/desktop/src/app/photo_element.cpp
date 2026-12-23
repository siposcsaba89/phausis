#include "app/photo_element.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/MeshUtilities.h>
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

void PhotoElement::place(std::optional<PixelRect> place)
{
    if (m_place == place)
        return;
    m_place = place;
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
    if (!m_place || !m_texture)
        return;
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const auto colour = Rml::Colourb(255, 255, 255).ToPremultiplied(GetComputedValues().opacity());
        Rml::MeshUtilities::GenerateQuad(mesh, {m_place->x, m_place->y}, {m_place->width, m_place->height}, colour,
            {0, 0}, {1, 1});
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(position(), m_texture);
}
}
