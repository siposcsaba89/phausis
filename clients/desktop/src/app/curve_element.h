#pragma once

#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include "logic/histogram.h"
#include "logic/window_content.h"

namespace desktop
{
/// <curve/>: the grid and the line of the tone curve. The points are elements of the class "point" inside it.
class CurveElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(CurveElement, Rml::Element)

    using Rml::Element::Element;

    /// Values from left to right, 0 to 1 from the bottom.
    void show(std::vector<float> line);
    void showPoints(const std::vector<CurveHandle> & points);
    /// Histograms of the values that go into the curve and of those that come out.
    void showTones(const std::optional<HistogramLine> & before, const std::optional<HistogramLine> & after);
protected:
    void OnRender() override;
    void OnResize() override;
    void OnPropertyChange(const Rml::PropertyIdSet & changed) override;
private:
    void build(Rml::Mesh & mesh);

    std::vector<CurveHandle> m_points;
    std::vector<Rml::Element *> m_elements; /// one for each point
    std::vector<float> m_line{0.0f, 1.0f};
    std::optional<HistogramLine> m_before;
    std::optional<HistogramLine> m_after;
    Rml::Geometry m_geometry;
    bool m_outdated = true;
};
}
