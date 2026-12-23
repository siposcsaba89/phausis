#include "logic/curve_tool.h"

#include <utility>

namespace desktop
{
namespace
{
constexpr float KEY_STEP = 0.01f;
constexpr float SNAP = 12.0f; /// dp
constexpr float SMALLEST_DRAG = 2.0f; /// dp
}

CurveTool::CurveTool(Editor & editor) :
    m_editor(editor)
{
}

CurvePoints CurveTool::points() const
{
    const auto state = m_editor.shownState();
    return state ? handlesOf(state->tone.curve, hasLook()) : CurvePoints();
}

std::vector<float> CurveTool::line() const
{
    const auto state = m_editor.shownState();
    return state ? curveLine(state->tone.curve, hasLook()) : curveLine({}, true);
}

std::optional<size_t> CurveTool::selected() const
{
    return m_selected && points() == m_points ? m_selected : std::nullopt;
}

void CurveTool::press(const CurvePointer & pointer)
{
    m_added_before = std::exchange(m_added, false);
    CurvePoints points = this->points();
    if (points.empty())
        return;
    std::optional<size_t> index = findPoint(points, pointer);
    if (!index)
    {
        Eigen::Vector2f position = pointer.position;
        const float on_line = valueOf(line(), position.x());
        if (std::abs(on_line - position.y()) * pointer.size.y() < SNAP)
            position.y() = on_line;
        index = addPoint(points, position);
        if (!index)
            return;
        m_added = true;
    }
    if (!m_editor.begin(model::ParamId::tone_curve, false))
        return;
    m_start = points;
    m_pressed = pointer.position;
    m_index = *index;
    m_dragging = true;
    m_moved = false;
    m_selected = index;
    if (m_added)
        change(std::move(points));
    else
        m_points = std::move(points);
}

void CurveTool::move(const CurvePointer & pointer)
{
    if (!isDragging())
        return;
    const Eigen::Vector2f way = pointer.position - m_pressed;
    m_moved |= way.cwiseProduct(pointer.size).norm() > SMALLEST_DRAG;
    if (!m_moved)
        return;
    CurvePoints points = m_start;
    if (canRemove(points, m_index) && isDraggedOut(pointer))
    {
        points.erase(points.begin() + std::ptrdiff_t(m_index));
        m_selected.reset();
    }
    else
    {
        points[m_index] = limitPoint(m_start, m_index, m_start[m_index] + way);
        m_selected = m_index;
    }
    change(std::move(points));
}

void CurveTool::release()
{
    if (isDragging())
        m_editor.commitChange();
    m_dragging = false;
}

bool CurveTool::isDragging() const
{
    return m_dragging && m_editor.isChanging();
}

void CurveTool::doubleClick()
{
    if (m_added || m_added_before || !isDragging())
        return;
    m_editor.cancelChange();
    m_dragging = false;
    remove(m_index);
}

void CurveTool::stepByKey(Eigen::Vector2f direction)
{
    const std::optional<size_t> index = selected();
    if (!index)
        return selectNext(1);
    if (isDragging() || (!m_editor.isChanging() && !m_editor.begin(model::ParamId::tone_curve, true)))
        return;
    CurvePoints points = m_points;
    points[*index] = limitPoint(m_points, *index, m_points[*index] + direction * KEY_STEP);
    change(std::move(points));
}

void CurveTool::selectNext(int step)
{
    if (isDragging())
        return;
    m_editor.finishKeys();
    const std::optional<size_t> index = selected();
    m_points = points();
    const int count = int(m_points.size());
    if (count > 0)
        m_selected = size_t(index ? (int(*index) + step + count) % count : step > 0 ? 0 : count - 1);
}

void CurveTool::removeSelected()
{
    if (const std::optional<size_t> index = selected(); index && !isDragging())
    {
        m_editor.finishKeys();
        remove(*index);
    }
}

void CurveTool::deselect()
{
    m_selected.reset();
}

CurveBackground CurveTool::background() const
{
    return m_background;
}

void CurveTool::setBackground(CurveBackground background)
{
    m_background = background;
}

bool CurveTool::hasLook() const
{
    const core::Document & document = *m_editor.document();
    return document.profiles().findOrDefault(m_editor.shownState()->profile)->look != nullptr;
}

void CurveTool::change(CurvePoints points)
{
    m_points = points;
    m_editor.setInChange(curveOf(std::move(points), hasLook()));
}

void CurveTool::remove(size_t index)
{
    CurvePoints points = m_points;
    if (!canRemove(points, index))
        return;
    points.erase(points.begin() + std::ptrdiff_t(index));
    m_selected.reset();
    m_editor.set(model::ParamId::tone_curve, curveOf(std::move(points), hasLook()));
}
}
