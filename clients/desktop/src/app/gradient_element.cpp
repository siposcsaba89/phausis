#include <app/gradient_element.h>

#include <utility>
#include <RmlUi/Core/ElementDocument.h>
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
constexpr float HANDLE_RADIUS = 4.5f; /// dp. A layout can say another
constexpr float MIDDLE_SIZE = 4.0f / 3.0f; /// of a handle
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
    const float radius = GetOwnerDocument()->GetAttribute<float>("gradient_handle", HANDLE_RADIUS) * dp;
    const auto dot = [&](model::Point place, float radius, Rml::Colourb colour) {
        const Rml::Vector2f centre(place.x, place.y);
        const std::vector<Rml::Vector2f> outline = circlePoints(centre, radius);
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
            dot(handle, radius, FULL);
        if (mark.turn)
            addLineOnPhoto(mesh, circlePoints({mark.turn->x, mark.turn->y}, radius), true, dp, FULL);
        dot(mark.middle, radius * MIDDLE_SIZE, mark.handles.empty() ? FULL : SELECTED);
    }
}
}
