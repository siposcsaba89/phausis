#pragma once

#include <optional>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include "logic/histogram.h"

namespace desktop
{
/// The strength is 0 to 1.
void addHistogram(Rml::Mesh & mesh, const HistogramShape & shape, Rml::Vector2f size, float strength, float dp);

/// <histogram/>: the colour channels over each other. Where they overlap, their colours add up.
class HistogramElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(HistogramElement, Rml::Element)

    using Rml::Element::Element;

    void show(const std::optional<HistogramShape> & shape);
protected:
    void OnRender() override;
    void OnResize() override;
    void OnPropertyChange(const Rml::PropertyIdSet & changed) override;
private:
    std::optional<HistogramShape> m_shape;
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
