#include "app/photo_element.h"

#include <algorithm>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
RMLUI_RTTI_Define(PhotoElement)

void PhotoElement::attach(const gpu::UiTexture & edited, const gpu::UiTexture & before)
{
    const auto make = [this](const gpu::UiTexture & texture) {
        return GetRenderManager()->MakeCallbackTexture([&texture](const Rml::CallbackTextureInterface & target) {
            target.SetTextureHandle(Rml::TextureHandle(&texture), {1, 1});
            return true;
        });
    };
    m_edited = make(edited);
    m_before = make(before);
}

void PhotoElement::split(std::optional<int> column)
{
    m_column = column;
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
    if (m_outline.empty() || !m_edited)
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
    if (!m_column)
        return m_geometry.Render(position(), m_edited);
    Rml::RenderManager & manager = *GetRenderManager();
    const Rml::Rectanglei all = manager.GetScissorRegion();
    const Rml::Rectanglei area = all.Valid() ? all : Rml::Rectanglei::FromSize(manager.GetViewport());
    const int line = std::clamp(int(position().x) + *m_column, area.Left(), area.Right());
    manager.SetScissorRegion(Rml::Rectanglei::FromCorners(area.TopLeft(), {line, area.Bottom()}));
    m_geometry.Render(position(), m_before);
    manager.SetScissorRegion(Rml::Rectanglei::FromCorners({line, area.Top()}, area.BottomRight()));
    m_geometry.Render(position(), m_edited);
    manager.SetScissorRegion(all);
}
}
