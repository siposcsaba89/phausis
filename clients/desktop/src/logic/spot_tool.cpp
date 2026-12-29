#include "logic/spot_tool.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <model/geometry.h>

namespace desktop
{
namespace
{
constexpr float WHEEL_SIZE = 1.1f;
constexpr auto WHEEL_REST = std::chrono::milliseconds(400);
constexpr auto DOUBLE_CLICK = std::chrono::milliseconds(500);
constexpr float SMALLEST_DRAG = 0.2f; /// of the reach
constexpr float INNER_EDGE = 0.4f;
constexpr float OUTER_EDGE = 0.8f;
constexpr float SMALLEST_INSIDE = 0.7f;

float distance(model::Point a, model::Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}
}

SpotTool::SpotTool(Editor & editor) :
    m_editor(editor)
{
}

bool SpotTool::start()
{
    m_drag.reset();
    m_wheel_end.reset();
    m_selected.reset();
    m_shows_circles = true;
    return true;
}

void SpotTool::setCanvas(const PixelRect & image, float reach)
{
    m_image = image;
    m_reach = reach;
}

const model::Spots & SpotTool::spots() const
{
    static const model::Spots none;
    const auto state = m_editor.document() ? m_editor.shownState() : nullptr;
    return state ? state->spots : none;
}

float SpotTool::scale() const
{
    const core::Document & document = *m_editor.document();
    const float image_width = model::geometryOf(document.info(), *m_editor.shownState()).imageSize().cast<float>().x();
    return m_image.width / image_width * float(document.sensorSize().width);
}

model::Point SpotTool::onCanvas(model::Point on_sensor) const
{
    const Eigen::Vector2f place = model::geometryOf(m_editor.document()->info(), *m_editor.shownState()).sensorToImage({on_sensor.x, on_sensor.y});
    return {m_image.x + place.x() * m_image.width, m_image.y + place.y() * m_image.height};
}

model::Point SpotTool::onSensor(model::Point on_canvas) const
{
    const Eigen::Vector2f place = model::geometryOf(m_editor.document()->info(), *m_editor.shownState()).imageToSensor(
        {(on_canvas.x - m_image.x) / m_image.width, (on_canvas.y - m_image.y) / m_image.height});
    return {place.x(), place.y()};
}

std::optional<size_t> SpotTool::selected() const
{
    return m_selected && *m_selected < spots().size() ? m_selected : std::nullopt;
}

std::optional<SpotTool::Found> SpotTool::find(model::Point point) const
{
    const model::Spots & spots = this->spots();
    if (spots.empty())
        return std::nullopt;
    const float scale = this->scale();
    if (const auto index = selected(); index && m_shows_circles)
    {
        const model::Spot & spot = spots[*index];
        const float radius = spot.radius * scale, away = distance(point, onCanvas(spot.centre));
        const float inside = std::max(radius - INNER_EDGE * m_reach, SMALLEST_INSIDE * m_reach);
        if (away < inside)
            return Found{*index, Part::Target};
        if (distance(point, onCanvas(spot.source)) < std::max(radius, SMALLEST_INSIDE * m_reach))
            return Found{*index, Part::Source};
        if (away < std::max(radius, inside) + OUTER_EDGE * m_reach)
            return Found{*index, Part::Edge};
    }
    std::optional<Found> found;
    float nearest = 0.0f;
    for (size_t i = 0; i < spots.size(); ++i)
        if (const float away = distance(point, onCanvas(spots[i].centre));
            away < std::max(spots[i].radius * scale, SMALLEST_INSIDE * m_reach) && (!found || away < nearest))
        {
            found = Found{i, Part::Target};
            nearest = away;
        }
    return found;
}

std::optional<SpotTool::Part> SpotTool::partAt(model::Point point) const
{
    return find(point).transform([](const Found & found) { return found.part; });
}

bool SpotTool::press(model::Point point)
{
    m_editor.finishKeys();
    m_wheel_end.reset();
    const std::optional<Found> found = find(point);
    if (!found)
        return false;
    m_selected = found->index;
    const model::Spot & spot = spots()[found->index];
    const model::Point centre = onCanvas(found->part == Part::Source ? spot.source : spot.centre);
    m_radius = spot.radius;
    m_drag = Drag{found->part, point, {centre.x - point.x, centre.y - point.y}, SMALLEST_DRAG * m_reach};
    return true;
}

bool SpotTool::canGrab(model::Point point) const
{
    return partAt(point).has_value();
}

void SpotTool::takeHold()
{
    if (m_drag)
        m_drag->slack = 0.0f;
}

void SpotTool::move(model::Point point)
{
    const auto index = selected();
    if (!m_drag || !index)
        return;
    if (!m_drag->moved)
    {
        if (distance(point, m_drag->start) <= m_drag->slack || !m_editor.beginSpot(*index, false))
            return;
        m_drag->moved = true;
    }
    if (!m_editor.isChanging())
        return;
    const model::Spot spot = spots()[*index];
    const model::Size size = m_editor.document()->sensorSize();
    if (m_drag->part == Part::Edge)
    {
        const model::Point centre = onCanvas(spot.centre);
        const float start = distance(m_drag->start, centre) / scale();
        return resize(m_radius + distance(point, centre) / scale() - start);
    }
    const model::Point place = onSensor({point.x + m_drag->grab.x, point.y + m_drag->grab.y});
    if (m_drag->part == Part::Target)
        return set(core::movedSpot(spot, place, size));
    model::Spot changed = core::withSource(spot, place, size);
    changed.own_source = true;
    set(changed);
}

void SpotTool::set(const model::Spot & spot)
{
    model::Spots changed = spots();
    changed[*selected()] = spot;
    m_editor.setInChange(model::ParamId::spots, std::move(changed));
}

void SpotTool::resize(float radius)
{
    model::Spot spot = spots()[*selected()];
    spot.radius = std::clamp(radius, model::Spot::MIN_RADIUS, model::Spot::MAX_RADIUS);
    set(core::withSource(spot, spot.source, m_editor.document()->sensorSize()));
}

void SpotTool::release()
{
    if (m_drag && m_drag->moved && selected())
        m_radius = spots()[*selected()].radius;
    m_drag.reset();
}

bool SpotTool::isDragging() const
{
    return m_drag.has_value();
}

bool SpotTool::cancelDrag()
{
    if (!m_drag && !m_wheel_end)
        return false;
    m_drag.reset();
    m_wheel_end.reset();
    m_editor.cancelChange();
    return true;
}

bool SpotTool::takesClicks() const
{
    return true;
}

void SpotTool::click(model::Point point)
{
    const core::Document * document = m_editor.document();
    const model::Point place{(point.x - m_image.x) / m_image.width, (point.y - m_image.y) / m_image.height};
    if (!document || place.x < 0.0f || place.y < 0.0f || place.x > 1.0f || place.y > 1.0f)
        return;
    const core::Time now = std::chrono::steady_clock::now();
    if (m_clicked && now - *m_clicked < DOUBLE_CLICK && distance(point, m_click) < m_reach)
        return;
    m_clicked = now;
    m_click = point;
    m_selected = spots().size();
    m_editor.addSpot(document->revision(), place, m_radius);
}

bool SpotTool::turnWheel(float steps, model::Point point)
{
    if (m_drag)
        return true;
    const std::optional<Found> found = find(point);
    if (!found || found->part == Part::Source)
        return false;
    if (m_editor.isChanging() && m_selected != found->index)
        m_editor.finishKeys();
    resizeBy(found->index, steps);
    return true;
}

void SpotTool::resizeSelected(float steps)
{
    if (const auto index = selected(); index && !m_drag)
        resizeBy(*index, steps);
}

void SpotTool::resizeBy(size_t index, float steps)
{
    m_selected = index;
    if (!m_editor.isChanging() && !m_editor.beginSpot(index, true))
        return;
    resize(spots()[index].radius * std::pow(WHEEL_SIZE, steps));
    m_radius = spots()[index].radius;
    m_wheel_end = std::chrono::steady_clock::now() + WHEEL_REST;
}

const char * SpotTool::cursorAt(model::Point point) const
{
    const std::optional<Part> part = partAt(point);
    return !part ? "cross" : part == Part::Edge ? "sideways" : "move";
}

std::optional<core::Time> SpotTool::nextDeadline() const
{
    return m_wheel_end;
}

void SpotTool::update()
{
    if (!m_wheel_end || std::chrono::steady_clock::now() < *m_wheel_end)
        return;
    m_wheel_end.reset();
    m_editor.finishKeys();
}

void SpotTool::removeSelected()
{
    m_editor.finishKeys();
    m_wheel_end.reset();
    if (const auto index = selected(); index && !m_drag)
    {
        m_selected.reset();
        m_editor.removeSpot(*index);
    }
}

void SpotTool::toggleCircles()
{
    m_shows_circles = !m_shows_circles;
}

bool SpotTool::showsCircles() const
{
    return m_shows_circles;
}

std::vector<SpotMark> SpotTool::marks() const
{
    std::vector<SpotMark> marks;
    if (!m_shows_circles || spots().empty())
        return marks;
    const float scale = this->scale();
    const model::Spots & spots = this->spots();
    for (size_t i = 0; i < spots.size(); ++i)
        marks.push_back({onCanvas(spots[i].centre), spots[i].radius * scale,
            selected() == i ? std::optional(onCanvas(spots[i].source)) : std::nullopt});
    return marks;
}
}
