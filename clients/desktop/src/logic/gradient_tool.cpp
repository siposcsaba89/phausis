#include <logic/gradient_tool.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <core/edit_rules.h>
#include <core/local_adjustments.h>

namespace desktop
{
namespace
{
using model::LinearShape;
using model::LocalAdjustment;
using model::Point;
using model::RadialShape;

constexpr float SMALLEST_SHAPE = 1.0f; /// of the reach
constexpr float TURN_HANDLE = 2.2f; /// of the reach, beside the edge
constexpr float FLATTEST = 0.2f; /// of a new ellipse
constexpr int ELLIPSE_POINTS = 120;

Point operator+(Point a, Point b)
{
    return {a.x + b.x, a.y + b.y};
}

Point operator-(Point a, Point b)
{
    return {a.x - b.x, a.y - b.y};
}

Point operator*(Point a, float factor)
{
    return {a.x * factor, a.y * factor};
}

float dot(Point a, Point b)
{
    return a.x * b.x + a.y * b.y;
}

float radians(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.0f;
}

Point directionOf(float degrees)
{
    return {std::cos(radians(degrees)), std::sin(radians(degrees))};
}

Point acrossOf(Point direction)
{
    return {-direction.y, direction.x};
}
}

GradientTool::GradientTool(Editor & editor) :
    m_editor(editor), m_canvas(editor)
{
}

bool GradientTool::start()
{
    m_drag.reset();
    m_draw_start.reset();
    m_drawn.reset();
    m_turned_to.reset();
    m_selected.reset();
    m_shape.reset();
    m_shows_lines = true;
    return true;
}

void GradientTool::setCanvas(const PixelRect & image, float reach)
{
    m_canvas.set(image, reach);
}

const model::LocalAdjustments & GradientTool::gradients() const
{
    static const model::LocalAdjustments none;
    const auto state = m_editor.document() ? m_editor.shownState() : nullptr;
    return state ? state->local_adjustments : none;
}

std::optional<size_t> GradientTool::selected() const
{
    return m_selected && *m_selected < gradients().size() ? m_selected : std::nullopt;
}

const LocalAdjustment * GradientTool::selectedGradient() const
{
    const std::optional<size_t> index = selected();
    return index ? &gradients()[*index] : nullptr;
}

void GradientTool::chooseShape(GradientShape shape)
{
    m_draw_start.reset();
    m_drawn.reset();
    m_shape = m_shape == shape || !canAdd() ? std::nullopt : std::optional(shape);
    if (!m_shape)
        return;
    m_shows_lines = true;
    m_selected.reset();
}

bool GradientTool::dropShape()
{
    return std::exchange(m_shape, std::nullopt).has_value();
}

std::optional<GradientShape> GradientTool::chosenShape() const
{
    return m_shape;
}

bool GradientTool::canAdd() const
{
    return m_editor.document() && m_editor.document()->checkEditable() && gradients().size() < LocalAdjustment::MAX_COUNT;
}

std::vector<GradientTool::Handle> GradientTool::handlesOf(const LocalAdjustment & gradient) const
{
    if (const auto * linear = std::get_if<LinearShape>(&gradient.shape))
    {
        const Point start = m_canvas.toCanvas(linear->start), end = m_canvas.toCanvas(linear->end);
        return {{Part::Middle, (start + end) * 0.5f}, {Part::Start, start}, {Part::End, end}};
    }
    const auto & radial = std::get<RadialShape>(gradient.shape);
    const Point centre = m_canvas.toCanvas(radial.centre), along = directionOf(radial.angle), across = acrossOf(along);
    const float x = radial.radius_x * m_canvas.scale(), y = radial.radius_y * m_canvas.scale();
    const float side = m_turned_to && dot(along, *m_turned_to) < 0.0f ? -1.0f : 1.0f;
    return {{Part::Middle, centre}, {Part::Right, centre + along * x}, {Part::Left, centre - along * x}, {Part::Below, centre + across * y},
        {Part::Above, centre - across * y}, {Part::Turn, centre + along * (side * (x + TURN_HANDLE * m_canvas.reach()))}};
}

std::optional<GradientTool::Found> GradientTool::find(Point point) const
{
    const model::LocalAdjustments & gradients = this->gradients();
    if (gradients.empty() || !m_shows_lines)
        return std::nullopt;
    const color::Geometry geometry = m_canvas.geometry();
    std::optional<Found> found;
    float nearest = m_canvas.reach();
    const auto look = [&](size_t index, const Handle & handle) {
        if (const float away = distance(point, handle.place); away < nearest)
        {
            found = Found{index, handle.part};
            nearest = away;
        }
    };
    if (const auto index = selected())
        for (const Handle & handle : handlesOf(core::onImage(gradients[*index], geometry)))
            look(*index, handle);
    if (!found)
        for (size_t i = 0; i < gradients.size(); ++i)
            look(i, handlesOf(core::onImage(gradients[i], geometry)).front());
    return found;
}

bool GradientTool::press(Point point)
{
    m_editor.finishKeys();
    if (m_shape)
    {
        m_draw_start = point;
        return true;
    }
    const std::optional<Found> found = find(point);
    if (!found)
        return false;
    if (m_selected != found->index)
        m_turned_to.reset();
    m_selected = found->index;
    m_drag = Drag{found->part, point, m_canvas.slack(), core::onImage(gradients()[found->index], m_canvas.geometry())};
    return true;
}

bool GradientTool::canGrab(Point point) const
{
    return m_shape || find(point);
}

void GradientTool::takeHold()
{
    if (m_drag)
        m_drag->slack = 0.0f;
}

void GradientTool::move(Point point)
{
    if (m_draw_start)
        return draw(point);
    const std::optional<size_t> index = selected();
    if (!m_drag || !index)
        return;
    if (!m_drag->moved)
    {
        if (distance(point, m_drag->start) <= m_drag->slack || !m_editor.beginGradient(*index, false))
            return;
        m_drag->moved = true;
    }
    if (!m_editor.isChanging())
        return;
    LocalAdjustment changed = m_drag->before;
    if (m_drag->part == Part::Turn)
        m_turned_to = point - m_canvas.toCanvas(std::get<RadialShape>(changed.shape).centre);
    if (auto * linear = std::get_if<LinearShape>(&changed.shape))
        moveLinear(*linear, point);
    else
        moveRadial(std::get<RadialShape>(changed.shape), point);
    changed = core::onSensor(std::move(changed), m_canvas.geometry());
    if (!core::checkLocalAdjustments({changed}))
        return;
    model::LocalAdjustments all = gradients();
    all[*index] = std::move(changed);
    m_editor.setInChange(model::ParamId::local_adjustments, std::move(all));
}

void GradientTool::moveLinear(LinearShape & shape, Point point) const
{
    const Point way = m_canvas.toImage(point) - m_canvas.toImage(m_drag->start);
    if (m_drag->part != Part::End)
        shape.start = shape.start + way;
    if (m_drag->part != Part::Start)
        shape.end = shape.end + way;
}

void GradientTool::moveRadial(RadialShape & shape, Point point) const
{
    if (m_drag->part == Part::Middle)
    {
        shape.centre = shape.centre + m_canvas.toImage(point) - m_canvas.toImage(m_drag->start);
        return;
    }
    const Point centre = m_canvas.toCanvas(shape.centre), old = m_drag->start - centre, now = point - centre;
    if (m_drag->part == Part::Turn)
    {
        const float turned = (std::atan2(now.y, now.x) - std::atan2(old.y, old.x)) * 180.0f / std::numbers::pi_v<float>;
        shape.angle = std::remainder(shape.angle + turned, 180.0f);
        return;
    }
    const bool is_x = m_drag->part == Part::Right || m_drag->part == Part::Left;
    const Point along = directionOf(shape.angle), axis = is_x ? along : acrossOf(along);
    const float side = m_drag->part == Part::Left || m_drag->part == Part::Above ? -1.0f : 1.0f;
    float & radius = is_x ? shape.radius_x : shape.radius_y;
    radius = std::clamp(radius + side * dot(now - old, axis) / m_canvas.scale(), LocalAdjustment::MIN_RADIUS, LocalAdjustment::MAX_RADIUS);
}

void GradientTool::draw(Point point)
{
    m_drawn.reset();
    if (!m_editor.document() || distance(point, *m_draw_start) < SMALLEST_SHAPE * m_canvas.reach())
        return;
    LocalAdjustment drawn;
    if (m_shape == GradientShape::Linear)
        drawn.shape = LinearShape{m_canvas.toImage(*m_draw_start), m_canvas.toImage(point)};
    else
    {
        const Point way = point - *m_draw_start;
        const float x = std::abs(way.x), y = std::abs(way.y), flattest = FLATTEST * std::max(x, y);
        const auto radius = [&](float pixels) {
            return std::clamp(std::max(pixels, flattest) / m_canvas.scale(), LocalAdjustment::MIN_RADIUS, LocalAdjustment::MAX_RADIUS);
        };
        drawn.shape = RadialShape{.centre = m_canvas.toImage(*m_draw_start), .radius_x = radius(x), .radius_y = radius(y)};
    }
    if (core::checkLocalAdjustments({core::onSensor(drawn, m_canvas.geometry())}))
        m_drawn = std::move(drawn);
}

void GradientTool::release()
{
    m_drag.reset();
    m_draw_start.reset();
    if (!m_drawn)
        return;
    if (const core::Document * document = m_editor.document())
    {
        m_selected = gradients().size();
        m_turned_to.reset();
        m_editor.addGradient(document->revision(), std::move(*m_drawn));
    }
    m_drawn.reset();
    m_shape.reset();
}

bool GradientTool::isDragging() const
{
    return m_drag || m_draw_start;
}

bool GradientTool::cancelDrag()
{
    if (m_draw_start)
    {
        m_draw_start.reset();
        m_drawn.reset();
        return true;
    }
    if (!m_drag)
        return false;
    m_drag.reset();
    m_editor.cancelChange();
    return true;
}

bool GradientTool::takesClicks() const
{
    return selected().has_value();
}

void GradientTool::click(Point)
{
    if (m_shows_lines)
        m_selected.reset();
}

const char * GradientTool::cursorAt(Point point) const
{
    if (m_shape)
        return "cross";
    const std::optional<Found> found = find(point);
    if (!found)
        return "arrow";
    const bool is_x = found->part == Part::Right || found->part == Part::Left;
    if (!is_x && found->part != Part::Below && found->part != Part::Above)
        return "move";
    const LocalAdjustment gradient = core::onImage(gradients()[found->index], m_canvas.geometry());
    const Point along = directionOf(std::get<RadialShape>(gradient.shape).angle);
    return (std::abs(along.x) > std::abs(along.y)) == is_x ? "sideways" : "upright";
}

void GradientTool::removeSelected()
{
    m_editor.finishKeys();
    if (const auto index = selected(); index && !isDragging())
    {
        m_selected.reset();
        m_editor.removeGradient(*index);
    }
}

void GradientTool::turnInsideOut()
{
    m_editor.finishKeys();
    const LocalAdjustment * gradient = selectedGradient();
    if (const auto * radial = gradient ? std::get_if<RadialShape>(&gradient->shape) : nullptr; radial && !isDragging())
        m_editor.changeGradient(*selected(), {.outside = !radial->outside});
}

bool GradientTool::worksOutside() const
{
    const LocalAdjustment * gradient = selectedGradient();
    const auto * radial = gradient ? std::get_if<RadialShape>(&gradient->shape) : nullptr;
    return radial && radial->outside;
}

void GradientTool::toggleLines()
{
    m_shows_lines = !m_shows_lines;
}

bool GradientTool::showsLines() const
{
    return m_shows_lines;
}

/// The part of an endless line that is on the image.
GradientMark::Line GradientTool::lineAcross(Point through, Point direction, bool is_full) const
{
    float from = -INFINITY, to = INFINITY;
    const auto cut = [&](float place, float way, float low, float high) {
        if (way == 0.0f)
        {
            if (place < low || place > high)
                to = -INFINITY;
            return;
        }
        const auto [near, far] = std::minmax((low - place) / way, (high - place) / way);
        from = std::max(from, near);
        to = std::min(to, far);
    };
    cut(through.x, direction.x, m_canvas.image().x, m_canvas.image().x + m_canvas.image().width);
    cut(through.y, direction.y, m_canvas.image().y, m_canvas.image().y + m_canvas.image().height);
    if (from >= to)
        return {};
    return {.points = {through + direction * from, through + direction * to}, .is_full = is_full};
}

GradientMark GradientTool::markOf(const LocalAdjustment & gradient, bool is_selected) const
{
    const std::vector<Handle> handles = handlesOf(gradient);
    GradientMark mark{.middle = handles.front().place};
    if (!is_selected)
        return mark;
    for (const Handle & handle : handles)
        if (handle.part == Part::Turn)
            mark.turn = handle.place;
        else
            mark.handles.push_back(handle.place);
    if (std::holds_alternative<LinearShape>(gradient.shape))
    {
        const Point start = handles[1].place, end = handles[2].place, across = acrossOf(end - start);
        for (const GradientMark::Line & line : {lineAcross(start, across, true), lineAcross(end, across, false)})
            if (!line.points.empty())
                mark.lines.push_back(line);
        mark.lines.push_back({.points = {start, end}});
        return mark;
    }
    const auto & radial = std::get<RadialShape>(gradient.shape);
    const Point along = directionOf(radial.angle), across = acrossOf(along);
    const auto ellipse = [&](float size, bool is_full) {
        GradientMark::Line line{.closed = true, .is_full = is_full};
        for (int i = 0; i < ELLIPSE_POINTS; ++i)
        {
            const Point unit = directionOf(360.0f * float(i) / ELLIPSE_POINTS);
            line.points.push_back(mark.middle + along * (unit.x * radial.radius_x * m_canvas.scale() * size) + across * (unit.y * radial.radius_y * m_canvas.scale() * size));
        }
        return line;
    };
    const bool has_inner = radial.feather > 0.0f && radial.feather < 1.0f;
    mark.lines.push_back(ellipse(1.0f, radial.outside || !has_inner));
    if (has_inner)
        mark.lines.push_back(ellipse(1.0f - radial.feather, !radial.outside));
    const bool is_right = distance(handles[1].place, *mark.turn) < distance(handles[2].place, *mark.turn);
    mark.lines.push_back({.points = {handles[is_right ? 1 : 2].place, *mark.turn}});
    return mark;
}

std::vector<GradientMark> GradientTool::marks() const
{
    std::vector<GradientMark> marks;
    if (!m_shows_lines || !m_editor.document())
        return marks;
    const model::LocalAdjustments & gradients = this->gradients();
    for (size_t i = 0; i < gradients.size(); ++i)
        marks.push_back(markOf(core::onImage(gradients[i], m_canvas.geometry()), !m_drawn && selected() == i));
    if (m_drawn)
        marks.push_back(markOf(*m_drawn, true));
    return marks;
}
}
