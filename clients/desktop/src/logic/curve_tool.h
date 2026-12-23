#pragma once

#include "logic/curve_points.h"
#include "logic/curve_tones.h"
#include "logic/editor.h"

namespace desktop
{
/// Changes the tone curve of the editor point by point. A drag or a held key is one change.
class CurveTool
{
public:
    explicit CurveTool(Editor & editor);

    /// Without a photo there are none.
    CurvePoints points() const;
    std::vector<float> line() const;
    /// Empty also when somebody else has changed the curve.
    std::optional<size_t> selected() const;

    /// Takes the point under the pointer or adds one.
    void press(const CurvePointer & pointer);
    void move(const CurvePointer & pointer);
    void release();
    bool isDragging() const;
    /// After press(). It removes the point, unless the first click has added it.
    void doubleClick();

    /// The change ends with Editor::finishKeys().
    void stepByKey(Eigen::Vector2f direction);
    void selectNext(int step);
    void removeSelected();
    void deselect();

    CurveBackground background() const;
    void setBackground(CurveBackground background);
    /// The profile of the photo has a camera look. There must be a photo.
    bool hasLook() const;
private:
    void change(CurvePoints points);
    void remove(size_t index);

    Editor & m_editor;
    CurveBackground m_background = CurveBackground::Before;
    CurvePoints m_points; /// as this tool has left them
    std::optional<size_t> m_selected;

    CurvePoints m_start;
    Eigen::Vector2f m_pressed{0.0f, 0.0f};
    size_t m_index = 0;
    bool m_dragging = false;
    bool m_moved = false;
    bool m_added = false;
    bool m_added_before = false; /// by the press before this one
};
}
