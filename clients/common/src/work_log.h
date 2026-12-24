#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <core/workspace.h>

namespace common
{
/// Writes the jobs and problems of a workspace into the log.
class WorkLog
{
public:
    explicit WorkLog(core::Workspace & workspace);
    ~WorkLog();
    WorkLog(const WorkLog &) = delete;
    WorkLog & operator=(const WorkLog &) = delete;
private:
    using Clock = std::chrono::steady_clock;

    void handle(const core::Event & event);
    void handle(const core::Job & job);

    core::Workspace & m_workspace;
    int m_subscription;
    std::map<uint64_t, std::optional<Clock::time_point>> m_started; /// empty after the end of the job
};
}
