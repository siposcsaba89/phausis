#include "logic/draw_reasons.h"

#include <algorithm>
#include <functional>

namespace desktop
{
std::string_view nameOf(DrawReason reason)
{
    switch (reason)
    {
    case DrawReason::Start: return "start";
    case DrawReason::WindowExposed: return "window exposed";
    case DrawReason::WindowSize: return "window size";
    case DrawReason::WindowState: return "window state";
    case DrawReason::Pointer: return "pointer";
    case DrawReason::Key: return "key";
    case DrawReason::Edit: return "edit";
    case DrawReason::Picture: return "picture";
    case DrawReason::Zoom: return "zoom";
    case DrawReason::Gallery: return "gallery";
    case DrawReason::Thumbnails: return "thumbnails";
    case DrawReason::UiTimer: return "UI timer";
    case DrawReason::Count: break;
    }
    return "unknown";
}

void DrawReasons::add(DrawReason reason)
{
    m_waiting[size_t(reason)] = true;
}

bool DrawReasons::any() const
{
    return std::ranges::any_of(m_waiting, std::identity());
}

std::string DrawReasons::take()
{
    std::string names;
    for (size_t i = 0; i < m_waiting.size(); ++i)
    {
        if (!m_waiting[i])
            continue;
        if (!names.empty())
            names += ", ";
        names += nameOf(DrawReason(i));
        ++m_counts[i];
    }
    m_waiting = {};
    return names;
}

int DrawReasons::count(DrawReason reason) const
{
    return m_counts[size_t(reason)];
}
}
