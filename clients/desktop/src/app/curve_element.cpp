#include "app/curve_element.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>
#include "app/shapes.h"
#include "logic/curve_points.h"

namespace desktop
{
namespace
{
constexpr int GRID = 4;
const Rml::Colourb GRID_COLOUR(255, 255, 255, 20);
const Rml::Colourb DIAGONAL_COLOUR(255, 255, 255, 34);
constexpr float LINE_WIDTH = 1.75f;
const Rml::Colourb BEFORE_COLOUR(255, 255, 255, 46);
const Rml::Colourb AFTER_COLOUR(176, 204, 255, 190);
constexpr float HIGHEST_TONE = 0.92f; /// of the drawing
constexpr float STEP = 1.5f; /// pixels
}

RMLUI_RTTI_Define(CurveElement)

void CurveElement::show(std::vector<float> line)
{
    if (m_line == line)
        return;
    m_line = std::move(line);
    m_outdated = true;
}

void CurveElement::showPoints(const std::vector<CurveHandle> & points)
{
    if (m_points == points)
        return;
    m_points = points;
    for (; m_elements.size() > points.size(); m_elements.pop_back())
        RemoveChild(m_elements.back());
    while (m_elements.size() < points.size())
    {
        Rml::Element * element = AppendChild(GetOwnerDocument()->CreateElement("div"));
        element->SetClass("point", true);
        element->SetInnerRML("<div class=\"rim\"><div/></div>");
        m_elements.push_back(element);
    }
    for (size_t i = 0; i < points.size(); ++i)
    {
        m_elements[i]->SetProperty(Rml::PropertyId::Left, Rml::Property(points[i].left, Rml::Unit::PERCENT));
        m_elements[i]->SetProperty(Rml::PropertyId::Top, Rml::Property(points[i].top, Rml::Unit::PERCENT));
        m_elements[i]->SetClass("selected", points[i].selected);
    }
}

void CurveElement::showTones(const std::optional<HistogramLine> & before, const std::optional<HistogramLine> & after)
{
    if (m_before == before && m_after == after)
        return;
    m_before = before;
    m_after = after;
    m_outdated = true;
}

void CurveElement::OnResize()
{
    m_outdated = true;
}

void CurveElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Color) || changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void CurveElement::OnRender()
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

void CurveElement::build(Rml::Mesh & mesh)
{
    const Rml::Vector2f size = GetBox().GetSize();
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
    const float opacity = GetComputedValues().opacity();
    const HistogramLine * scale = m_before ? &*m_before : m_after ? &*m_after : nullptr;
    const float highest = scale ? std::max(1e-6f, *std::ranges::max_element(*scale)) : 1.0f;
    const auto outline = [&](const HistogramLine & heights) {
        std::vector<Rml::Vector2f> points;
        for (size_t i = 0; i < heights.size(); ++i)
            points.push_back({size.x * float(i) / float(heights.size() - 1),
                              size.y * (1.0f - std::min(1.0f, heights[i] / highest * HIGHEST_TONE))});
        return points;
    };
    if (m_before)
    {
        const auto colour = BEFORE_COLOUR.ToPremultiplied(opacity);
        addArea(mesh, outline(*m_before), size.y, colour, colour);
    }
    const auto grid = GRID_COLOUR.ToPremultiplied(opacity);
    for (int i = 1; i < GRID; ++i)
    {
        const float share = float(i) / GRID;
        Rml::MeshUtilities::GenerateQuad(mesh, {std::round(size.x * share), 0.0f}, {std::round(dp), size.y}, grid);
        Rml::MeshUtilities::GenerateQuad(mesh, {0.0f, std::round(size.y * share)}, {size.x, std::round(dp)}, grid);
    }
    const std::array diagonal{Rml::Vector2f(0.0f, size.y), Rml::Vector2f(size.x, 0.0f)};
    addLine(mesh, diagonal, false, dp, DIAGONAL_COLOUR.ToPremultiplied(opacity));

    if (m_after)
        addLine(mesh, outline(*m_after), false, dp, AFTER_COLOUR.ToPremultiplied(opacity));

    std::vector<Rml::Vector2f> line;
    const int steps = std::max(2, int(size.x / STEP));
    for (int i = 0; i <= steps; ++i)
    {
        const float x = float(i) / float(steps);
        line.push_back({x * size.x, (1.0f - valueOf(m_line, x)) * size.y});
    }
    addLine(mesh, line, false, LINE_WIDTH * dp, GetComputedValues().color().ToPremultiplied(opacity));
}
}
