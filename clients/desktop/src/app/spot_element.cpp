#include "app/spot_element.h"

#include <algorithm>
#include <array>
#include <utility>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Mesh.h>
#include "app/shapes.h"

namespace desktop
{
namespace
{
const Rml::Colourb LINE(255, 255, 255, 235);
const Rml::Colourb OTHER(255, 255, 255, 150);
constexpr float SMALLEST_RADIUS = 5.0f; /// dp
}

RMLUI_RTTI_Define(SpotElement)

void SpotElement::show(std::vector<SpotMark> marks)
{
    if (m_marks == marks)
        return;
    m_marks = std::move(marks);
    redraw();
}

void SpotElement::build(Rml::Mesh & mesh)
{
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
    const auto line = [&](std::span<const Rml::Vector2f> points, bool closed, Rml::Colourb colour) {
        addLineOnPhoto(mesh, points, closed, dp, colour);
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
            line(circlePoints(source, radius), true, OTHER);
        }
        line(circlePoints(centre, radius), true, mark.source ? LINE : OTHER);
    }
}
}
