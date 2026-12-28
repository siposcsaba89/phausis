#include "app/crop_element.h"

#include <algorithm>
#include <cmath>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
namespace
{
const Rml::Colourb OUTSIDE(16, 16, 17, 165); /// the ground of the window, so only the photo becomes darker
const Rml::Colourb LINE(255, 255, 255, 215);
const Rml::Colourb GRID(255, 255, 255, 130);
const Rml::Colourb GRID_SHADOW(0, 0, 0, 90); /// beside each line, for bright photos
const Rml::Colourb HANDLE(255, 255, 255, 255);
constexpr float HANDLE_LENGTH = 18.0f; /// dp. A layout can say others
constexpr float HANDLE_WIDTH = 3.0f; /// dp
}

RMLUI_RTTI_Define(CropElement)

void CropElement::show(const PixelRect & frame, bool with_grid)
{
    if (m_frame == frame && m_with_grid == with_grid)
        return;
    m_frame = frame;
    m_with_grid = with_grid;
    m_outdated = true;
}

void CropElement::OnResize()
{
    m_outdated = true;
}

void CropElement::OnRender()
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

void CropElement::build(Rml::Mesh & mesh)
{
    const Rml::Vector2f size = GetBox().GetSize();
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
    const Rml::Vector2f low = Rml::Vector2f(m_frame.x, m_frame.y).Round();
    const Rml::Vector2f high = Rml::Vector2f(m_frame.x + m_frame.width, m_frame.y + m_frame.height).Round();
    const auto fill = [&](Rml::Vector2f from, Rml::Vector2f to, Rml::Colourb colour) {
        Rml::MeshUtilities::GenerateQuad(mesh, from, to - from, colour.ToPremultiplied());
    };
    fill({0.0f, 0.0f}, {size.x, low.y}, OUTSIDE);
    fill({0.0f, high.y}, size, OUTSIDE);
    fill({0.0f, low.y}, {low.x, high.y}, OUTSIDE);
    fill({high.x, low.y}, {size.x, high.y}, OUTSIDE);

    const float line = std::max(1.0f, std::round(dp));
    if (m_with_grid)
        for (int i = 1; i < 3; ++i)
        {
            const Rml::Vector2f place = (low + (high - low) * (float(i) / 3.0f)).Round();
            fill({place.x, low.y}, {place.x + line, high.y}, GRID);
            fill({low.x, place.y}, {high.x, place.y + line}, GRID);
            fill({place.x + line, low.y}, {place.x + 2.0f * line, high.y}, GRID_SHADOW);
            fill({low.x, place.y + line}, {high.x, place.y + 2.0f * line}, GRID_SHADOW);
        }
    fill(low - Rml::Vector2f(line, line), {high.x + line, low.y}, LINE);
    fill({low.x - line, high.y}, high + Rml::Vector2f(line, line), LINE);
    fill({low.x - line, low.y}, {low.x, high.y}, LINE);
    fill({high.x, low.y}, {high.x + line, high.y}, LINE);

    const auto size_of = [this, dp](const char * name, float usual) {
        return GetOwnerDocument()->GetAttribute<float>(name, usual) * dp;
    };
    const float width = std::round(size_of("crop_handle_width", HANDLE_WIDTH));
    const float handle = size_of("crop_handle", HANDLE_LENGTH);
    const Rml::Vector2f length(std::min(handle, m_frame.width / 4.0f), std::min(handle, m_frame.height / 4.0f));
    const Rml::Vector2f middle = ((low + high) * 0.5f - length * 0.5f).Round();
    for (const bool at_end : {false, true})
    {
        const float x = at_end ? high.x : low.x - width;
        const float y = at_end ? high.y : low.y - width;
        fill({middle.x, y}, {middle.x + length.x, y + width}, HANDLE);
        fill({x, middle.y}, {x + width, middle.y + length.y}, HANDLE);
        for (const bool at_right : {false, true})
        {
            const float start = at_right ? high.x + width - length.x : low.x - width;
            fill({start, y}, {start + length.x, y + width}, HANDLE);
            const float side = at_right ? high.x : low.x - width;
            const float top = at_end ? high.y + width - length.y : low.y - width;
            fill({side, top}, {side + width, top + length.y}, HANDLE);
        }
    }
}
}
