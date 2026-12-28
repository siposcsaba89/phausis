#include <report.h>

#include <algorithm>
#include <iostream>

namespace measure
{
void writeLine(const std::string & line)
{
    const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
    std::cout << std::format("{:%T} {}", now, line) << std::endl;
}

void Series::add(double value)
{
    m_values.push_back(value);
}

size_t Series::count() const
{
    return m_values.size();
}

std::string Series::text() const
{
    if (m_values.empty())
        return "none";
    std::vector<double> sorted = m_values;
    std::ranges::sort(sorted);
    const auto at = [&](double share) { return sorted[size_t(share * double(sorted.size() - 1) + 0.5)]; };
    return std::format("n {} median {:.1f} p95 {:.1f} worst {:.1f} best {:.1f}", sorted.size(), at(0.5), at(0.95), sorted.back(),
        sorted.front());
}

double Stopwatch::lap()
{
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(now - std::exchange(m_start, now)).count();
}
}
