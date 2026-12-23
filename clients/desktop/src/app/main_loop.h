#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <SDL3/SDL.h>

namespace desktop
{
/// SDL for the time of the program.
class SdlSession
{
public:
    SdlSession();
    ~SdlSession();
    SdlSession(const SdlSession &) = delete;
    SdlSession & operator=(const SdlSession &) = delete;

    /// Empty when SDL has started.
    const std::string & error() const;
private:
    std::string m_error;
};

/// Ends the sleep of the main loop from any thread. Many calls give one event.
class WakeUp
{
public:
    WakeUp();

    std::function<void()> signal() const;
    /// True when it is the event of a signal.
    bool take(const SDL_Event & event);
private:
    uint32_t m_type;
    std::shared_ptr<std::atomic<bool>> m_pending = std::make_shared<std::atomic<bool>>(false);
};
}
