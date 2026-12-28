#pragma once

#include <chrono>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace measure
{
/// Everything goes to the standard output, which the app sends to its result file.
void writeLine(const std::string & line);

template <typename... Values>
void report(std::format_string<Values...> text, Values &&... values)
{
    writeLine(std::format(text, std::forward<Values>(values)...));
}

/// Times in milliseconds.
class Series
{
public:
    void add(double value);
    size_t count() const;
    /// Number, median, 95 % and worst.
    std::string text() const;
private:
    std::vector<double> m_values;
};

class Stopwatch
{
public:
    /// Milliseconds since the start or the last call.
    double lap();
private:
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
};
}
