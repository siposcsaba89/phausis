#pragma once

#include <vector>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include "logic/spot_tool.h"

namespace desktop
{
/// <spots/>: the circles of the spot tool. The pointer goes through to the photo.
class SpotElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(SpotElement, Rml::Element)

    using Rml::Element::Element;

    /// Relative to the element.
    void show(std::vector<SpotMark> marks);
protected:
    void OnRender() override;
private:
    void build(Rml::Mesh & mesh);

    std::vector<SpotMark> m_marks;
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
