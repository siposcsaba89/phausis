#pragma once

#include <chrono>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include <model/error.h>

namespace measure
{
/// Everything goes to the standard output, which the app sends to its result file.
void writeLine(const std::string & line);

template <typename... Values>
void report(std::format_string<Values...> text, Values &&... values)
{
    writeLine(std::format(text, std::forward<Values>(values)...));
}

template <typename T>
std::string answer(const model::Result<T> & result)
{
    return result ? "done" : std::format("refused with code {}: {}", int(result.error().code), result.error().message);
}

/// The verdict depends only on what is on the disk afterwards.
inline void check(const std::string & action, bool is_right, const std::string & answer)
{
    report("  {:<5} {}: {}", is_right ? "ok" : "WRONG", action, answer);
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
