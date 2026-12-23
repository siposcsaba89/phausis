#pragma once

#include <cstdio>
#include <string>

namespace desktop::dev
{
class Report
{
public:
    void check(const std::string & name, bool passed, const std::string & details = {})
    {
        std::printf("%s  %s%s%s\n", passed ? "ok    " : "FAILED", name.c_str(), details.empty() ? "" : ": ",
            details.c_str());
        std::fflush(stdout);
        ++(passed ? m_passed : m_failed);
    }
    int finish() const
    {
        std::printf("%d passed, %d failed\n", m_passed, m_failed);
        return m_failed == 0 ? 0 : 1;
    }
private:
    int m_passed = 0;
    int m_failed = 0;
};
}
