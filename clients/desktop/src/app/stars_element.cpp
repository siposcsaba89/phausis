#include "app/stars_element.h"

#include <algorithm>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>
#include <core/mark.h>
#include "app/shapes.h"

namespace desktop
{
namespace
{
constexpr int COUNT = core::Mark::MAX_RATING;
constexpr float OUTLINE_OPACITY = 0.45f;
constexpr float LINE_WIDTH = 0.075f; /// of the height
}

RMLUI_RTTI_Define(StarsElement)

int StarsElement::starAt(float x)
{
    const float place = (x - GetAbsoluteOffset(Rml::BoxArea::Content).x) / std::max(1.0f, GetBox().GetSize().x);
    return std::clamp(1 + int(place * COUNT), 1, COUNT);
}

bool StarsElement::isSecondClick() const
{
    return m_is_second_click;
}

void StarsElement::ProcessDefaultAction(Rml::Event & event)
{
    Element::ProcessDefaultAction(event);
    if (event == Rml::EventId::Dblclick)
        m_is_second_click = true;
    else if (event == Rml::EventId::Mousedown || event == Rml::EventId::Click)
        m_is_second_click = false;
}

void StarsElement::OnResize()
{
    m_outdated = true;
}

void StarsElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Color) || changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void StarsElement::OnAttributeChange(const Rml::ElementAttributes & changed)
{
    Element::OnAttributeChange(changed);
    m_outdated = true;
}

void StarsElement::OnRender()
{
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const int rating = GetAttribute<int>("rating", 0);
        const Rml::Vector2f size = GetBox().GetSize();
        const float step = size.x / COUNT;
        const float radius = std::min(step, size.y) * 0.46f;
        const float opacity = GetComputedValues().opacity();
        const auto filled = GetComputedValues().color().ToPremultiplied(opacity);
        const auto outline = GetComputedValues().color().ToPremultiplied(opacity * OUTLINE_OPACITY);
        for (int i = 0; i < COUNT; ++i)
        {
            const Rml::Vector2f centre((float(i) + 0.5f) * step, size.y * 0.53f);
            const std::vector<Rml::Vector2f> points = starPoints(centre, radius, radius * 0.45f);
            const bool is_filled = i < rating;
            if (is_filled)
                addShape(mesh, points, centre, filled);
            addLine(mesh, points, true, size.y * LINE_WIDTH, is_filled ? filled : outline);
        }
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
}
}
