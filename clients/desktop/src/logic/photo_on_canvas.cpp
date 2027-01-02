#include <logic/photo_on_canvas.h>

#include <cmath>
#include <model/geometry.h>

namespace desktop
{
namespace
{
constexpr float SMALLEST_DRAG = 0.2f; /// of the reach
}

float distance(model::Point a, model::Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

PhotoOnCanvas::PhotoOnCanvas(const Editor & editor) :
    m_editor(editor)
{
}

void PhotoOnCanvas::set(const PixelRect & image, float reach)
{
    m_image = image;
    m_reach = reach;
}

const PixelRect & PhotoOnCanvas::image() const
{
    return m_image;
}

float PhotoOnCanvas::reach() const
{
    return m_reach;
}

float PhotoOnCanvas::slack() const
{
    return SMALLEST_DRAG * m_reach;
}

color::Geometry PhotoOnCanvas::geometry() const
{
    return model::geometryOf(m_editor.document()->info(), *m_editor.shownState());
}

float PhotoOnCanvas::scale() const
{
    return m_image.width / float(geometry().imageSize().x()) * float(m_editor.document()->sensorSize().width);
}

model::Point PhotoOnCanvas::toCanvas(model::Point on_image) const
{
    return {m_image.x + on_image.x * m_image.width, m_image.y + on_image.y * m_image.height};
}

model::Point PhotoOnCanvas::toImage(model::Point on_canvas) const
{
    return {(on_canvas.x - m_image.x) / m_image.width, (on_canvas.y - m_image.y) / m_image.height};
}
}
