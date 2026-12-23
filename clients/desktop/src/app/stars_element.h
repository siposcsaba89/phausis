#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>

namespace desktop
{
/// <stars rating="3"/>: five stars in the colour of the text, those above the rating only as outlines.
class StarsElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(StarsElement, Rml::Element)

    using Rml::Element::Element;

    /// 1 to 5 for a place on the screen.
    int starAt(float x);
protected:
    void OnRender() override;
    void OnResize() override;
    void OnPropertyChange(const Rml::PropertyIdSet & changed) override;
    void OnAttributeChange(const Rml::ElementAttributes & changed) override;
private:
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
