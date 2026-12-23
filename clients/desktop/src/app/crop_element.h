#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include "logic/view.h"

namespace desktop
{
/// <crop/>: the frame of the crop tool. Everything outside the frame is darkened.
class CropElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(CropElement, Rml::Element)

    using Rml::Element::Element;

    /// Relative to the element.
    void show(const PixelRect & frame, bool with_grid);
protected:
    void OnRender() override;
    void OnResize() override;
private:
    void build(Rml::Mesh & mesh);

    PixelRect m_frame;
    bool m_with_grid = false;
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
