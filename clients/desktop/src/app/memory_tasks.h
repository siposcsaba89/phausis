#pragma once

#include <functional>
#include <optional>
#include <app/part.h>
#include <logic/memory_relief.h>

namespace desktop
{
/// Gives memory back before the system ends the program, and most of it while the program is in the background. It does something only on
/// systems that end programs for their memory.
class MemoryTasks final : public Part
{
public:
    struct Callbacks
    {
        std::function<void()> drop_prepared; /// photos and previews that nobody asked for yet
        std::function<void()> drop_pictures; /// kept ones that are not visible
        std::function<void()> load_again; /// the photo that was given back in the background
        std::function<void()> wake_up; /// calls update() soon
    };

    MemoryTasks(const Shared & shared, Callbacks callbacks);
    ~MemoryTasks() override;

    void update() override;
    std::optional<core::Time> nextDeadline() const override;
private:
    /// SDL tells these events only to a watcher, they never come through the queue. It does so on the thread of the main loop.
    static bool SDLCALL watch(void * self, SDL_Event * event);
    void rest();
    void returnToScreen();
    void relieve(MemoryRelief relief);

    const Shared & m_shared;
    const Callbacks m_callbacks;
    std::optional<core::Time> m_left_at; /// while the program is in the background
    bool m_is_resting = false;
    bool m_has_returned = false;
    bool m_is_warned = false;
    core::Time m_looked_at{};
    MemoryRelief m_last = MemoryRelief::None;
};
}
