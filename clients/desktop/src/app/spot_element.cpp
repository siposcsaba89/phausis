#include "app/spot_element.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/RenderManager.h>
#include "app/shapes.h"

namespace desktop
{
namespace
{
const Rml::Colourb LINE(255, 255, 255, 235);
const Rml::Colourb OTHER(255, 255, 255, 150);
const Rml::Colourb SHADOW(0, 0, 0, 130); /// around each line, for bright photos
constexpr float LINE_WIDTH = 1.5f; /// dp
constexpr float SHADOW_WIDTH = 3.5f; /// dp
constexpr float SMALLEST_RADIUS = 5.0f; /// dp

std::vector<Rml::Vector2f> circle(Rml::Vector2f centre, float radius)
{
    std::vector<Rml::Vector2f> points(size_t(std::clamp(radius * 1.5f, 24.0f, 160.0f)));
    for (size_t i = 0; i < points.size(); ++i)
    {
        const float angle = 2.0f * std::numbers::pi_v<float> * float(i) / float(points.size());
        points[i] = centre + Rml::Vector2f(std::cos(angle), std::sin(angle)) * radius;
    }
    return points;
}
}

RMLUI_RTTI_Define(SpotElement)

void SpotElement::show(std::vector<SpotMark> marks)
{
    if (m_marks == marks)
        return;
    m_marks = std::move(marks);
    m_outdated = true;
}

void SpotElement::OnRender()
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

void SpotElement::build(Rml::Mesh & mesh)
{
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
    const auto line = [&](std::span<const Rml::Vector2f> points, bool closed, Rml::Colourb colour) {
        addLine(mesh, points, closed, SHADOW_WIDTH * dp, SHADOW.ToPremultiplied());
        addLine(mesh, points, closed, LINE_WIDTH * dp, colour.ToPremultiplied());
    };
    for (const SpotMark & mark : m_marks)
    {
        const Rml::Vector2f centre(mark.centre.x, mark.centre.y);
        const float radius = std::max(mark.radius, SMALLEST_RADIUS * dp);
        if (mark.source)
        {
            const Rml::Vector2f source(mark.source->x, mark.source->y), way = centre - source;
            const float length = way.Magnitude();
            if (length > 2.0f * radius)
                line(std::array{source + way * (radius / length), centre - way * (radius / length)}, false, OTHER);
            line(circle(source, radius), true, OTHER);
        }
        line(circle(centre, radius), true, mark.source ? LINE : OTHER);
    }
}
}
