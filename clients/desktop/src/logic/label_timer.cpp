#include "logic/label_timer.h"

#include <utility>

namespace desktop
{
void LabelTimer::move(const void * control, double now)
{
    if (std::exchange(m_control, control) != control)
        m_shown = m_dismissed = false;
    if (!m_shown)
        m_due = control && !m_dismissed ? now + REST : NEVER;
}

void LabelTimer::dismiss()
{
    m_due = NEVER;
    m_shown = false;
    m_dismissed = true;
}

bool LabelTimer::takeDue(double now)
{
    if (now < m_due)
        return false;
    m_due = NEVER;
    m_shown = true;
    return true;
}

double LabelTimer::due() const
{
    return m_due;
}

bool LabelTimer::isShown() const
{
    return m_shown;
}
}
