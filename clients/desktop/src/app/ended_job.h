#pragma once

#include <optional>
#include <string>
#include <core/jobs.h>
#include <core/workspace.h>
#include "logic/texts.h"

union SDL_Event;

namespace desktop
{
/// Whether a text about work that has ended in the background is in the window. It stays until the user was there for a while.
class EndedNotice
{
public:
    /// Also lets the window ask for attention when another one has the keyboard.
    void show();
    void hide();
    bool isShown() const { return m_is_shown; }
    /// Whoever was away must see it too.
    void handle(const SDL_Event & event);
    /// Returns true when its time has just ended.
    bool update();
    std::optional<core::Time> nextDeadline() const { return m_until; }
private:
    bool m_is_shown = false;
    std::optional<core::Time> m_until;
};

/// Every photo or file has a result without an error.
bool isComplete(const core::Job & job);
/// " About 3 minutes left.", or nothing while that is not known.
std::string timeLeft(const Texts & texts, const core::Job & job, core::Time started);
}
