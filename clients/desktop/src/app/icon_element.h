#pragma once

#include <string_view>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>

namespace desktop
{
/// <icon name="undo"/>: a line drawing in the colour of the text.
class IconElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(IconElement, Rml::Element)

    using Rml::Element::Element;

    static bool isKnown(std::string_view name);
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
