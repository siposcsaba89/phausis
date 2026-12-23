#pragma once

#include <limits>

namespace desktop
{
/// Decides when the label of a control appears: once, after the pointer has rested on it. Times are milliseconds.
class LabelTimer
{
public:
    static constexpr double REST = 600.0;

    /// Null when the pointer is on nothing that has a label.
    void move(const void * control, double now);
    /// Until the pointer has been on something else.
    void dismiss();
    /// True once, when the label has to appear.
    bool takeDue(double now);
    double due() const; /// infinite when nothing will appear by itself
    bool isShown() const;
private:
    static constexpr double NEVER = std::numeric_limits<double>::infinity();

    const void * m_control = nullptr; /// only to compare
    double m_due = NEVER;
    bool m_shown = false;
    bool m_dismissed = false;
};
}
