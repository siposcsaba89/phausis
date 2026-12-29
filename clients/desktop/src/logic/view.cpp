#include "logic/view.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace desktop
{
namespace
{
constexpr double LARGEST_ZOOM = 4.0;
constexpr double ZOOM_TIME = 45.0;
constexpr double LONGEST_FRAME = 40.0;
}

void View::setPhoto(model::Size size)
{
    m_photo = size;
    m_zoom = m_target = 0.0;
    m_centre_x = m_centre_y = 0.5;
    m_moving = m_held = false;
}

void View::setPhotoSize(model::Size size)
{
    if (m_photo == size)
        return;
    m_photo = size;
    limitCentre();
}

void View::setCanvas(model::Size size)
{
    if (m_canvas == size)
        return;
    m_canvas = size;
    limitCentre();
}

model::Size View::canvas() const
{
    return m_canvas;
}

model::Size View::photo() const
{
    return m_photo;
}

double View::fitZoom() const
{
    if (m_photo.width <= 0 || m_photo.height <= 0 || m_canvas.width <= 0 || m_canvas.height <= 0)
        return 1.0;
    return std::min({1.0, double(m_canvas.width) / m_photo.width, double(m_canvas.height) / m_photo.height});
}

double View::zoom() const
{
    return std::max(m_zoom, fitZoom());
}

bool View::isFit() const
{
    return m_zoom <= 0.0;
}

bool View::isMoving() const
{
    return m_moving || m_held;
}

bool View::isAnimated() const
{
    return m_moving;
}

void View::zoomTo(double target, model::Point anchor)
{
    if (m_photo.width <= 0)
        return;
    if (isFit())
    {
        m_zoom = fitZoom();
        m_centre_x = m_centre_y = 0.5;
    }
    m_target = target <= 0.0 ? 0.0 : std::min(target, LARGEST_ZOOM);
    m_anchor = anchor;
    m_way.reset();
    m_moving = true;
}

void View::zoomBy(double factor, model::Point anchor)
{
    const double from = !m_moving ? zoom() : m_target > 0.0 ? m_target : fitZoom();
    const double next = from * factor;
    zoomTo(next <= fitZoom() ? 0.0 : next, anchor);
}

PixelRect View::areaBetween(model::Point corner, model::Point other) const
{
    const auto side = [](float one, float two, int canvas) {
        const float limit = float(canvas), start = std::clamp(std::min(one, two), 0.0f, limit);
        return std::pair(start, std::clamp(std::max(one, two), 0.0f, limit) - start);
    };
    const auto [x, width] = side(corner.x, other.x, m_canvas.width);
    const auto [y, height] = side(corner.y, other.y, m_canvas.height);
    return {x, y, width, height};
}

bool View::zoomToArea(const PixelRect & area, float smallest_side)
{
    const PixelRect photo = place({0.0f, 0.0f, 1.0f, 1.0f});
    const float left = std::max(area.x, photo.x), right = std::min(area.x + area.width, photo.x + photo.width);
    const float top = std::max(area.y, photo.y), bottom = std::min(area.y + area.height, photo.y + photo.height);
    if (m_photo.width <= 0 || right - left < std::max(1.0f, smallest_side) || bottom - top < std::max(1.0f, smallest_side))
        return false;
    const double factor = std::min(m_canvas.width / double(right - left), m_canvas.height / double(bottom - top));
    const double wanted = zoom() * factor;
    zoomTo(wanted <= fitZoom() ? 0.0 : wanted, {});
    if (m_target <= 0.0)
        return true;
    const model::Point centre{((left + right) * 0.5f - photo.x) / photo.width, ((top + bottom) * 0.5f - photo.y) / photo.height};
    if (std::abs(m_target / m_zoom - 1.0) < 1e-3)
        show(m_target, centre);
    else
        m_way = WayToArea{m_zoom, m_centre_x, m_centre_y, centre.x, centre.y};
    return true;
}

void View::pinch(double factor, model::Point from, model::Point to)
{
    if (m_photo.width <= 0)
        return;
    m_moving = false;
    m_held = true;
    if (factor != 1.0)
    {
        zoomBy(factor, from);
        m_moving = false;
        setZoom(m_target > 0.0 ? m_target : fitZoom());
        if (m_target <= 0.0)
            m_zoom = 0.0;
    }
    pan(to.x - from.x, to.y - from.y);
}

void View::letGo()
{
    m_held = false;
}

void View::setZoom(double zoom)
{
    const double old = std::exchange(m_zoom, zoom);
    if (m_way)
    {
        const double rest = (1.0 / zoom - 1.0 / m_target) / (1.0 / m_way->from_zoom - 1.0 / m_target);
        m_centre_x = m_way->to_x + (m_way->from_x - m_way->to_x) * rest;
        m_centre_y = m_way->to_y + (m_way->from_y - m_way->to_y) * rest;
        return limitCentre();
    }
    m_centre_x += (m_anchor.x - m_canvas.width * 0.5) * (1.0 / old - 1.0 / zoom) / m_photo.width;
    m_centre_y += (m_anchor.y - m_canvas.height * 0.5) * (1.0 / old - 1.0 / zoom) / m_photo.height;
    limitCentre();
}

void View::animate(double milliseconds)
{
    if (!m_moving)
        return;
    const double goal = m_target > 0.0 ? m_target : fitZoom();
    const double old = m_zoom;
    double next = old * std::pow(goal / old, 1.0 - std::exp(-std::min(milliseconds, LONGEST_FRAME) / ZOOM_TIME));
    const bool arrived = std::abs(std::log(next / goal)) < 0.003;
    if (arrived)
        next = goal;
    setZoom(next);
    if (arrived)
    {
        m_moving = false;
        if (m_target <= 0.0)
            m_zoom = 0.0;
    }
}

void View::pan(float x, float y)
{
    if (isFit() || m_moving)
        return;
    m_centre_x -= x / (m_zoom * m_photo.width);
    m_centre_y -= y / (m_zoom * m_photo.height);
    limitCentre();
}

void View::centreOn(model::Point point)
{
    if (isFit() || m_moving)
        return;
    m_centre_x = point.x;
    m_centre_y = point.y;
    limitCentre();
}

model::Point View::centre() const
{
    return {float(m_centre_x), float(m_centre_y)};
}

void View::show(double zoom, model::Point centre)
{
    m_moving = m_held = false;
    m_zoom = zoom <= 0.0 ? 0.0 : std::max(zoom, fitZoom());
    m_centre_x = centre.x;
    m_centre_y = centre.y;
    limitCentre();
}

model::Rect View::region() const
{
    const Axis x = axis(m_photo.width, m_canvas.width, m_centre_x);
    const Axis y = axis(m_photo.height, m_canvas.height, m_centre_y);
    return {float(x.start) / x.length, float(y.start) / y.length, float(x.visible) / x.length,
            float(y.visible) / y.length};
}

model::Size View::size() const
{
    return {axis(m_photo.width, m_canvas.width, m_centre_x).visible,
            axis(m_photo.height, m_canvas.height, m_centre_y).visible};
}

PixelRect View::place(const model::Rect & region) const
{
    const auto place = [](const Axis & axis, float start, float share) {
        return std::pair(float(axis.offset - axis.start) + start * axis.length, share * axis.length);
    };
    const auto [x, width] = place(axis(m_photo.width, m_canvas.width, m_centre_x), region.x, region.width);
    const auto [y, height] = place(axis(m_photo.height, m_canvas.height, m_centre_y), region.y, region.height);
    return {x, y, width, height};
}

std::optional<model::Point> View::photoPoint(model::Point canvas_point) const
{
    const PixelRect photo = place({0.0f, 0.0f, 1.0f, 1.0f});
    const model::Point point{(canvas_point.x - photo.x) / photo.width, (canvas_point.y - photo.y) / photo.height};
    const auto is_inside = [](float share) { return share >= 0.0f && share <= 1.0f; };
    return is_inside(point.x) && is_inside(point.y) ? std::optional(point) : std::nullopt;
}

View::Axis View::axis(int photo, int canvas, double centre) const
{
    Axis result;
    result.length = std::max(1, int(std::lround(photo * zoom())));
    result.visible = std::clamp(result.length, 1, std::max(1, canvas));
    if (result.length > canvas)
        result.start = std::clamp(int(std::lround(centre * result.length - canvas * 0.5)), 0,
            result.length - result.visible);
    else
        result.offset = (canvas - result.length) / 2;
    return result;
}

void View::limitCentre()
{
    if (isFit() || m_photo.width <= 0 || m_photo.height <= 0)
        return;
    const auto limit = [this](double & centre, int photo, int canvas) {
        const double half = canvas / (2.0 * m_zoom * photo);
        centre = half >= 0.5 ? 0.5 : std::clamp(centre, half, 1.0 - half);
    };
    limit(m_centre_x, m_photo.width, m_canvas.width);
    limit(m_centre_y, m_photo.height, m_canvas.height);
}
}
