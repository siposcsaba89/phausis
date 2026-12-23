#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

namespace desktop
{
/// Results of numbered requests that arrive on any thread and in any order. Only the newest one is kept, and nothing
/// older than a result that was already there.
template <typename T>
class Newest
{
public:
    /// False when the result came too late.
    bool put(uint64_t number, T value)
    {
        std::optional<T> dropped(std::move(value));
        const std::lock_guard lock(m_mutex);
        if (number <= m_number)
            return false;
        m_number = number;
        std::swap(m_value, dropped);
        return true;
    }

    std::optional<T> take()
    {
        const std::lock_guard lock(m_mutex);
        return std::exchange(m_value, std::nullopt);
    }

    /// Results up to this number are of no use any more.
    void forget(uint64_t number)
    {
        std::optional<T> dropped;
        const std::lock_guard lock(m_mutex);
        if (number <= m_number)
            return;
        m_number = number;
        std::swap(m_value, dropped);
    }

    bool isWaiting() const
    {
        const std::lock_guard lock(m_mutex);
        return m_value.has_value();
    }
private:
    mutable std::mutex m_mutex;
    uint64_t m_number = 0;
    std::optional<T> m_value;
};
}
