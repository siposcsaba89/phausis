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

void PhotoElement::fit(model::Size picture, bool is_centred)
{
    m_fitted = picture;
    m_is_centred = is_centred;
    if (picture.width <= 0 || picture.height <= 0)
        return place({});
    const Rml::Vector2f box = GetBox().GetSize(), size(float(picture.width), float(picture.height));
    const Rml::Vector2f shown = (size * std::min(box.x / size.x, box.y / size.y)).Round();
    const Rml::Vector2f corner = is_centred ? ((box - shown) * 0.5f).Round() : Rml::Vector2f();
    place(outlineOf({corner.x, corner.y, shown.x, shown.y}));
}

void PhotoElement::OnResize()
{
    Element::OnResize();
    if (m_fitted)
        fit(*m_fitted, m_is_centred);
}

void PhotoElement::average(int points, model::Point pixel)
{
    m_outdated |= m_points != points || m_pixel != pixel;
    m_points = points;
    m_pixel = pixel;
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
        const auto offset = [this](int i) { return (float(i) + 0.5f) / float(m_points) - 0.5f; };
        for (int layer = 0; layer < m_points * m_points; ++layer)
        {
            // each layer over the ones below it leaves the average of all
            const auto colour = Rml::Colourb(255, 255, 255).ToPremultiplied(GetComputedValues().opacity() / float(layer + 1));
            const float right = offset(layer % m_points) * m_pixel.x, down = offset(layer / m_points) * m_pixel.y;
            const int first = int(mesh.vertices.size());
            for (const PicturePoint & point : m_outline)
                mesh.vertices.push_back({{point.canvas.x, point.canvas.y}, colour, {point.texture.x + right, point.texture.y + down}});
            for (int i = 2; i < int(m_outline.size()); ++i)
                mesh.indices.insert(mesh.indices.end(), {first, first + i - 1, first + i});
        }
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
