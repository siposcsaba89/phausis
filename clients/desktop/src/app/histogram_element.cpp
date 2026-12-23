#include "app/histogram_element.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>
#include "app/shapes.h"

namespace desktop
{
namespace
{
constexpr std::array<std::array<float, 3>, 3> TINTS{{{150, 44, 44}, {40, 128, 60}, {46, 74, 168}}};
}

void addHistogram(Rml::Mesh & mesh, const HistogramShape & shape, Rml::Vector2f size, float strength, float dp)
{
    const float highest = size.y - 6.0f * dp;
    std::vector<Rml::Vector2f> outline(HistogramShape::POINTS);
    for (size_t channel = 0; channel < TINTS.size(); ++channel)
    {
        // without alpha the colours are added to what is there
        const auto shade = [&](float part_of_strength) {
            const auto part = [&](size_t i) {
                return Rml::byte(TINTS[channel][i] * part_of_strength * strength);
            };
            return Rml::ColourbPremultiplied(part(0), part(1), part(2), 0);
        };
        for (size_t i = 0; i < outline.size(); ++i)
            outline[i] = {size.x * float(i) / float(outline.size() - 1),
                          size.y - shape.heights[channel][i] * highest};
        addArea(mesh, outline, size.y, shade(0.85f), shade(0.55f));
        addLine(mesh, outline, false, dp, shade(0.7f));
    }
}

RMLUI_RTTI_Define(HistogramElement)

void HistogramElement::show(const std::optional<HistogramShape> & shape)
{
    if (m_shape == shape)
        return;
    m_shape = shape;
    m_outdated = true;
}

void HistogramElement::OnResize()
{
    m_outdated = true;
}

void HistogramElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void HistogramElement::OnRender()
{
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        if (m_shape)
            addHistogram(mesh, *m_shape, GetBox().GetSize(), GetComputedValues().opacity(),
                Rml::ElementUtilities::GetDensityIndependentPixelRatio(this));
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
}
}
