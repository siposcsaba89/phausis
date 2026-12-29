#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <app/part.h>

namespace desktop
{
/// Shows long work outside of the window too, where it can also be stopped.
class WorkTasks final : public Part
{
public:
    WorkTasks(const Shared & shared, std::function<void()> wake_up);
    ~WorkTasks() override;

    void update() override;
    std::optional<core::Time> nextDeadline() const override;
private:
    void handle(const core::Event & event);
    void show();

    const Shared & m_shared;
    int m_subscription = 0;
    std::set<uint64_t> m_jobs;
    bool m_is_shown = false;
    bool m_is_outdated = false;
    core::Time m_shown_at{};
    std::shared_ptr<std::atomic<uint64_t>> m_cancelled = std::make_shared<std::atomic<uint64_t>>(0); /// or 0
};
}
