#include <logic/copy_speed.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <utility>
#include <logic/file_messages.h>

namespace desktop
{
namespace
{
/// Long enough for the pauses in which a copy is checked.
const std::chrono::seconds WINDOW{15};
const std::chrono::seconds SHORTEST{2};
/// The first half of the progress of a file is the copying, the second the check.
const double COPYING = 0.5;
}

CopySpeed::CopySpeed(std::vector<uint64_t> sizes) :
    m_sizes(std::move(sizes)), m_total(std::accumulate(m_sizes.begin(), m_sizes.end(), uint64_t(0)))
{
}

void CopySpeed::look(const core::Job & job, core::Time now)
{
    uint64_t done = 0;
    for (size_t i = 0; i < std::min(job.items.size(), m_sizes.size()); ++i)
        done += job.items[i].result ? m_sizes[i] :
            uint64_t(double(m_sizes[i]) * std::clamp(double(job.items[i].progress) / COPYING, 0.0, 1.0));
    m_samples.push_back({now, done});
    while (m_samples.size() > 2 && m_samples[1].time <= now - WINDOW)
        m_samples.pop_front();
}

uint64_t CopySpeed::done() const
{
    return m_samples.empty() ? 0 : m_samples.back().done;
}

std::optional<double> CopySpeed::speed() const
{
    if (m_samples.empty() || m_samples.back().time - m_samples.front().time < SHORTEST || m_samples.back().done <= m_samples.front().done)
        return std::nullopt;
    return double(m_samples.back().done - m_samples.front().done) /
        std::chrono::duration<double>(m_samples.back().time - m_samples.front().time).count();
}

std::optional<double> CopySpeed::secondsLeft() const
{
    return speed().transform([&](double speed) { return double(m_total - done()) / speed; });
}

std::string describeTimeLeft(const Texts & texts, const CopySpeed & speed)
{
    const std::optional<double> left = speed.secondsLeft();
    return left ? texts.counted("topbar.time_left", std::max<size_t>(size_t(std::ceil(*left / 60.0)), 1)) : std::string();
}

std::vector<std::string> describeSpeed(const Texts & texts, const CopySpeed & speed)
{
    std::string amount = texts("import.copied_size", {{"done", sizeText(texts, speed.done())}, {"all", sizeText(texts, speed.total())}});
    const std::optional<double> now = speed.speed();
    if (!now)
        return {std::move(amount)};
    amount += " " + texts("import.speed", {{"size", sizeText(texts, uint64_t(*now))}});
    return {std::move(amount), describeTimeLeft(texts, speed)};
}
}
