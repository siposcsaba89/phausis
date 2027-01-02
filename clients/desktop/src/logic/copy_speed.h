#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>
#include <core/jobs.h>
#include <core/workspace.h>
#include <logic/texts.h>

namespace desktop
{
/// How much an import has copied, how fast, and how long it still takes. The speed is the one of the last seconds.
class CopySpeed
{
public:
    CopySpeed() = default;
    /// The sizes of the files, in the order of the job.
    explicit CopySpeed(std::vector<uint64_t> sizes);

    void look(const core::Job & job, core::Time now);
    uint64_t done() const;
    uint64_t total() const { return m_total; }
    /// Bytes in a second. Empty until enough is known.
    std::optional<double> speed() const;
    std::optional<double> secondsLeft() const;
private:
    struct Sample
    {
        core::Time time;
        uint64_t done = 0;
    };

    std::vector<uint64_t> m_sizes;
    uint64_t m_total = 0;
    std::deque<Sample> m_samples;
};

/// The amount and the speed in the first line, the time that is left in the second, as far as they are known.
std::vector<std::string> describeSpeed(const Texts & texts, const CopySpeed & speed);
std::string describeTimeLeft(const Texts & texts, const CopySpeed & speed);
}
