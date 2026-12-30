#include "app/ended_job.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <SDL3/SDL.h>

namespace desktop
{
namespace
{
constexpr std::chrono::seconds LONGEST_NOTICE{20};

bool isInput(const SDL_Event & event)
{
    return event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL ||
        event.type == SDL_EVENT_FINGER_DOWN;
}

void callForAttention()
{
    if (SDL_GetKeyboardFocus())
        return;
    if (SDL_Window ** windows = SDL_GetWindows(nullptr))
    {
        if (windows[0])
            SDL_FlashWindow(windows[0], SDL_FLASH_UNTIL_FOCUSED);
        SDL_free(windows);
    }
}
}

void EndedNotice::show()
{
    m_is_shown = true;
    m_until.reset();
    callForAttention();
}

void EndedNotice::hide()
{
    m_is_shown = false;
    m_until.reset();
}

void EndedNotice::handle(const SDL_Event & event)
{
    if (m_is_shown && !m_until && isInput(event))
        m_until = std::chrono::steady_clock::now() + LONGEST_NOTICE;
}

bool EndedNotice::update()
{
    if (!m_until || *m_until > std::chrono::steady_clock::now())
        return false;
    hide();
    return true;
}

bool isComplete(const core::Job & job)
{
    return !job.cancelled && std::ranges::all_of(job.items, [](const core::JobItem & item) { return item.result && *item.result; });
}

std::string timeLeft(const Texts & texts, const core::Job & job, core::Time started)
{
    const double done = job.progress(), passed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (done <= 0.02 || passed <= 5.0)
        return {};
    return " " + texts.counted("topbar.time_left", size_t(std::ceil(passed * (1.0 - done) / done / 60.0)));
}
}
