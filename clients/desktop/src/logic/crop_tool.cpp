#include "logic/crop_tool.h"

#include <algorithm>
#include <cmath>
#include <core/param_list.h>
#include <model/geometry.h>

namespace desktop
{
namespace
{
constexpr float SMALLEST_DRAG = 0.2f; /// of the reach
constexpr double SMALLEST_SHARE = 0.011; /// of a side of the photo, a little more than the core allows

bool isTall(const Eigen::Vector2i & size)
{
    return size.y() > size.x();
}

model::ParamId differenceOf(const model::EditPatch & before, const model::EditPatch & after)
{
    std::optional<model::ParamId> found;
    for (const model::ParamId id : {model::ParamId::crop, model::ParamId::angle, model::ParamId::turn})
    {
        const auto old = before.values.find(id), now = after.values.find(id);
        const bool same = old == before.values.end() ? now == after.values.end() :
            now != after.values.end() && old->second == now->second;
        if (same)
            continue;
        if (found)
            return model::ParamId::crop;
        found = id;
    }
    return found.value_or(model::ParamId::crop);
}
}

CropTool::CropTool(Editor & editor) :
    m_editor(editor)
{
}

bool CropTool::start()
{
    m_drag.reset();
    m_fitted.reset();
    m_ratio = CropRatio::Free;
    m_tall = false;
    m_steps = {Step()};
    m_step = 0;
    return m_editor.beginTool(core::Operation::SetCrop,
        {model::ParamId::crop, model::ParamId::angle, model::ParamId::turn});
}

bool CropTool::isOpen() const
{
    return m_editor.isToolOpen();
}

void CropTool::stop(bool keep)
{
    m_drag.reset();
    if (isOpen())
        keep ? m_editor.commitTool() : m_editor.cancelTool();
}

void CropTool::setCanvas(model::Size canvas, float margin, float reach)
{
    m_canvas = canvas;
    m_margin = margin;
    m_reach = reach;
}

color::Framing CropTool::framing() const
{
    return m_editor.shownState()->framing;
}

color::Geometry CropTool::geometry(const color::Framing & framing) const
{
    model::EditState state = *m_editor.shownState();
    state.framing = framing;
    return model::geometryOf(m_editor.document()->info(), state);
}

ImageView CropTool::view() const
{
    return viewWithSurroundings(geometry(framing()), m_canvas, m_margin);
}

PixelRect CropTool::frame() const
{
    const ImageView view = this->view();
    const Eigen::Vector2d start = view.to_canvas.translation();
    const Eigen::Vector2d size = view.to_canvas.linear() * view.geometry.imageSize().cast<double>();
    return {float(start.x()), float(start.y()), float(size.x()), float(size.y())};
}

model::Size CropTool::pictureSize() const
{
    const ImageView view = this->view();
    const Eigen::Vector2d size = wholePhoto(view.geometry).imageSize().cast<double>() * view.to_canvas.linear()(0, 0);
    return {std::max(1, int(std::lround(size.x()))), std::max(1, int(std::lround(size.y())))};
}

std::optional<FramePart> CropTool::partAt(model::Point point) const
{
    const PixelRect frame = this->frame();
    const auto partOf = [this](float place, float length) -> std::optional<int> {
        const float inner = std::min(m_reach, length / 3.0f);
        if (place < -m_reach || place > length + m_reach)
            return std::nullopt;
        return place < inner ? -1 : place > length - inner ? 1 : 0;
    };
    const std::optional<int> x = partOf(point.x - frame.x, frame.width);
    const std::optional<int> y = partOf(point.y - frame.y, frame.height);
    return x && y ? std::optional(FramePart{*x, *y}) : std::nullopt;
}

bool CropTool::press(model::Point point)
{
    if (!isOpen())
        return true;
    if (const std::optional<FramePart> part = partAt(point))
        m_drag = Drag{*part, point, view(), SMALLEST_DRAG * m_reach};
    return true;
}

bool CropTool::canGrab(model::Point point) const
{
    return partAt(point).has_value();
}

void CropTool::takeHold()
{
    if (m_drag)
        m_drag->slack = 0.0f;
}

void CropTool::move(model::Point point)
{
    if (!isDragging())
        return;
    const Eigen::Vector2d on_canvas(point.x - m_drag->start.x, point.y - m_drag->start.y);
    m_drag->moved |= on_canvas.norm() > m_drag->slack;
    if (!m_drag->moved)
        return;
    const color::Geometry & geometry = m_drag->view.geometry;
    const double scale = m_drag->view.to_canvas.linear()(0, 0);
    const Eigen::Vector2d way = on_canvas / scale;
    if (m_drag->part == FramePart())
        return setFrame(geometry, moveFrame(geometry, way));
    const double smallest = std::max(2.0 * m_reach / scale,
        SMALLEST_SHARE * wholePhoto(geometry).imageSize().maxCoeff());
    setFrame(geometry, resizeFrame(geometry, m_drag->part, way, wantedRatio(), smallest));
}

void CropTool::release()
{
    m_drag.reset();
    remember();
}

bool CropTool::isDragging() const
{
    return m_drag && isOpen();
}

bool CropTool::cancelDrag()
{
    if (!isOpen() || (!m_drag && !m_editor.isChanging()))
        return false;
    m_drag.reset();
    goTo(m_step);
    return true;
}

bool CropTool::turnWheel(float, model::Point)
{
    return true;
}

const char * CropTool::cursorAt(model::Point point) const
{
    const std::optional<FramePart> part = partAt(point);
    return !part ? "arrow" : *part == FramePart() ? "move" : part->y == 0 ? "sideways" : part->x == 0 ? "upright" :
        part->x == part->y ? "falling" : "rising";
}

void CropTool::remember()
{
    if (!isOpen() || m_drag || m_editor.isChanging())
        return;
    const model::EditPatch & patch = m_editor.toolPatch();
    if (patch != m_steps[m_step].patch)
    {
        m_steps.resize(m_step + 1);
        m_steps.push_back({patch, differenceOf(m_steps[m_step].patch, patch)});
        ++m_step;
    }
    m_steps[m_step].ratio = m_ratio;
    m_steps[m_step].tall = m_tall;
}

void CropTool::undo()
{
    if (!cancelDrag() && undoSetting())
        goTo(m_step - 1);
}

void CropTool::redo()
{
    if (!cancelDrag() && redoSetting())
        goTo(m_step + 1);
}

std::optional<model::ParamId> CropTool::undoSetting() const
{
    return isOpen() && m_step > 0 ? std::optional(m_steps[m_step].setting) : std::nullopt;
}

std::optional<model::ParamId> CropTool::redoSetting() const
{
    return isOpen() && m_step + 1 < m_steps.size() ? std::optional(m_steps[m_step + 1].setting) : std::nullopt;
}

void CropTool::goTo(size_t step)
{
    m_step = step;
    m_ratio = m_steps[step].ratio;
    m_tall = m_steps[step].tall;
    m_editor.setToolPatch(m_steps[step].patch);
}

CropRatio CropTool::ratio() const
{
    return m_ratio;
}

std::optional<double> CropTool::wantedRatio() const
{
    double ratio = 1.0;
    switch (m_ratio)
    {
    case CropRatio::Free: return std::nullopt;
    case CropRatio::Original:
    {
        const Eigen::Vector2i photo = geometry({}).imageSize();
        ratio = double(photo.maxCoeff()) / photo.minCoeff();
        break;
    }
    case CropRatio::Square: break;
    case CropRatio::ThreeToTwo: ratio = 3.0 / 2.0; break;
    case CropRatio::FourToThree: ratio = 4.0 / 3.0; break;
    case CropRatio::SixteenToNine: ratio = 16.0 / 9.0; break;
    }
    return m_tall ? 1.0 / ratio : ratio;
}

void CropTool::chooseRatio(CropRatio ratio)
{
    if (!isOpen())
        return;
    cancelDrag();
    m_ratio = ratio;
    color::Framing before = framing();
    if (m_fitted == before.crop)
        before.crop = m_fitted_from;
    const Eigen::Vector2i size = geometry(before).imageSize();
    m_tall = isTall(ratio == CropRatio::Original || size.x() == size.y() ? wholePhoto(geometry(before)).imageSize() : size);
    if (const std::optional<double> wanted = wantedRatio())
        fit(*wanted);
    remember();
}

void CropTool::swapSides()
{
    if (!isOpen())
        return;
    cancelDrag();
    m_tall = !m_tall;
    const Eigen::Vector2d size = geometry(framing()).imageSize().cast<double>();
    fit(wantedRatio().value_or(size.y() / size.x()));
    remember();
}

void CropTool::fit(double ratio)
{
    color::Framing from = framing();
    if (m_fitted != from.crop)
        m_fitted_from = from.crop;
    from.crop = m_fitted_from;
    const color::Geometry geometry = this->geometry(from);
    const Frame frame = largestFrame(geometry, ratio);
    if (frame.size == geometry.imageSize().cast<double>())
        set(model::ParamId::crop, from.crop);
    else
        setFrame(geometry, frame);
    m_fitted = framing().crop;
}

void CropTool::turn(int quarters)
{
    if (!isOpen())
        return;
    cancelDrag();
    const int turned = ((framing().turn / 90 + quarters) % 4 + 4) % 4 * 90;
    m_tall ^= quarters % 2 != 0;
    set(model::ParamId::turn, std::to_string(turned));
    remember();
}

void CropTool::reset()
{
    if (!isOpen())
        return;
    cancelDrag();
    m_ratio = CropRatio::Free;
    set(model::ParamId::crop, color::Crop());
    set(model::ParamId::angle, 0.0f);
    set(model::ParamId::turn, std::string("0"));
    remember();
}

bool CropTool::canReset() const
{
    return isOpen() && framing() != color::Framing();
}

void CropTool::set(model::ParamId id, model::ParamValue value)
{
    if (core::storedValue(*m_editor.shownState(), id) != value)
        m_editor.setInChange(id, std::move(value));
}

void CropTool::setFrame(const color::Geometry & geometry, const Frame & frame)
{
    if (const color::Crop crop = cropOf(geometry, frame); color::isUsable(crop))
        set(model::ParamId::crop, crop);
}
}
