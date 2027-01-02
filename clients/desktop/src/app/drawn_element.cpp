#include <app/drawn_element.h>

#include <utility>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
RMLUI_RTTI_Define(DrawnElement)

void DrawnElement::redraw()
{
    m_outdated = true;
}

void DrawnElement::OnRender()
{
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        build(mesh);
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
}
}
