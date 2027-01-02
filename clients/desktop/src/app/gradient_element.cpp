#include <app/gradient_element.h>

#include <utility>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Mesh.h>
#include <app/shapes.h>

namespace desktop
{
namespace
{
const Rml::Colourb FULL(255, 255, 255, 235);
const Rml::Colourb FAINT(255, 255, 255, 120);
const Rml::Colourb SELECTED(242, 166, 90, 255);
constexpr float HANDLE_RADIUS = 4.5f; /// dp
constexpr float MIDDLE_RADIUS = 6.0f; /// dp
}

RMLUI_RTTI_Define(GradientElement)

void GradientElement::show(std::vector<GradientMark> marks)
{
    if (m_marks == marks)
        return;
    m_marks = std::move(marks);
    redraw();
}

void GradientElement::build(Rml::Mesh & mesh)
{
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
    const auto dot = [&](model::Point place, float radius, Rml::Colourb colour) {
        const Rml::Vector2f centre(place.x, place.y);
        const std::vector<Rml::Vector2f> outline = circlePoints(centre, radius * dp);
        addLineOnPhoto(mesh, outline, true, dp, colour);
        addShape(mesh, outline, centre, colour.ToPremultiplied());
    };
    for (const GradientMark & mark : m_marks)
    {
        for (const GradientMark::Line & line : mark.lines)
        {
            std::vector<Rml::Vector2f> points;
            for (const model::Point point : line.points)
                points.emplace_back(point.x, point.y);
            addLineOnPhoto(mesh, points, line.closed, dp, line.is_full ? FULL : FAINT);
        }
        for (const model::Point handle : mark.handles)
            dot(handle, HANDLE_RADIUS, FULL);
        if (mark.turn)
            addLineOnPhoto(mesh, circlePoints({mark.turn->x, mark.turn->y}, HANDLE_RADIUS * dp), true, dp, FULL);
        dot(mark.middle, MIDDLE_RADIUS, mark.handles.empty() ? FULL : SELECTED);
    }
}
}
