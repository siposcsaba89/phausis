#include <app/memory_tasks.h>

#include <utility>
#include <log/log.h>
#include <system/system.h>

namespace desktop
{
namespace
{
constexpr std::chrono::seconds SHORT_ABSENCE{3}; /// nothing has to be loaded again after it. Android stops programs after 10 s
constexpr std::chrono::seconds LOOK_WHILE_BUSY{1};
constexpr std::chrono::seconds LOOK_AT_REST{10};
constexpr uint64_t MB = uint64_t(1) << 20;
}

MemoryTasks::MemoryTasks(const Shared & shared, Callbacks callbacks) :
    m_shared(shared), m_callbacks(std::move(callbacks))
{
    SDL_AddEventWatch(watch, this);
}

MemoryTasks::~MemoryTasks()
{
    SDL_RemoveEventWatch(watch, this);
}

bool SDLCALL MemoryTasks::watch(void * self, SDL_Event * event)
{
    MemoryTasks & tasks = *static_cast<MemoryTasks *>(self);
    if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND)
        tasks.m_left_at = std::chrono::steady_clock::now();
    else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND)
        tasks.m_has_returned = true;
    else if (event->type == SDL_EVENT_LOW_MEMORY)
        tasks.m_is_warned = true;
    else
        return true;
    tasks.m_callbacks.wake_up();
    return true;
}

void MemoryTasks::update()
{
    if (std::exchange(m_has_returned, false))
        returnToScreen();
    const std::optional<uint64_t> spare = system::spareMemory();
    const core::Time now = std::chrono::steady_clock::now();
    if (m_left_at)
    {
        m_is_warned = false; // Android also sends one whenever the window disappears
        if (!m_is_resting && (now >= *m_left_at + SHORT_ABSENCE || (spare && reliefFor(*spare, false) != MemoryRelief::None)))
            rest();
        return;
    }
    if (!m_is_warned && (!spare || now < m_looked_at + LOOK_WHILE_BUSY))
        return;
    m_looked_at = now;
    const bool is_warned = std::exchange(m_is_warned, false);
    const MemoryRelief relief = reliefFor(spare.value_or(0), is_warned);
    if (relief != std::exchange(m_last, relief))
        logging::info("Memory: {} MB to spare{}, relief {}", spare.value_or(0) / MB, is_warned ? " and a warning" : "", int(relief));
    relieve(relief);
}

std::optional<core::Time> MemoryTasks::nextDeadline() const
{
    if (m_left_at)
        return m_is_resting ? std::nullopt : std::optional(*m_left_at + SHORT_ABSENCE);
    return system::spareMemory() ? std::optional(m_looked_at + LOOK_AT_REST) : std::nullopt;
}

void MemoryTasks::rest()
{
    m_is_resting = true;
    relieve(MemoryRelief::KeptPictures);
    m_shared.workspace.renderer().pause(true);
    logging::info("In the background, the photos leave the graphics memory");
}

void MemoryTasks::returnToScreen()
{
    m_left_at.reset();
    if (!std::exchange(m_is_resting, false))
        return;
    m_shared.workspace.renderer().pause(false);
    m_callbacks.load_again();
}

void MemoryTasks::relieve(MemoryRelief relief)
{
    if (relief >= MemoryRelief::Prepared)
        m_callbacks.drop_prepared();
    if (relief >= MemoryRelief::KeptPictures)
        m_callbacks.drop_pictures();
    if (relief >= MemoryRelief::KeptDetail)
        m_shared.workspace.renderer().releaseKeptDetail();
    if (relief >= MemoryRelief::OtherPhotos)
        m_shared.workspace.renderer().releaseOtherPhotos();
}
}
