#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Mesh.h>

namespace desktop
{
/// Draws a mesh that is built again only after redraw().
class DrawnElement : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(DrawnElement, Rml::Element)

    using Rml::Element::Element;
protected:
    void redraw();
    void OnRender() override;
    virtual void build(Rml::Mesh & mesh) = 0;
private:
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
