#include "capture.h"

#include <charconv>

namespace rawio
{
namespace
{
const int64_t MAX_ISO = 100'000'000;
const double MAX_SHUTTER_SECONDS = 7.0 * 24.0 * 3600.0;
const double MAX_APERTURE = 1000.0;
const double MAX_FOCAL_LENGTH = 100'000.0;
const int MAX_OFFSET_HOURS = 14;

/// Every 'd' in the pattern is a digit, the other characters stand for themselves.
bool hasShape(std::string_view text, std::string_view pattern)
{
    if (text.size() != pattern.size())
        return false;
    for (size_t i = 0; i < text.size(); ++i)
        if (pattern[i] == 'd' ? text[i] < '0' || text[i] > '9' : text[i] != pattern[i])
            return false;
    return true;
}

int number(std::string_view text, size_t at, size_t count)
{
    int value = 0;
    std::from_chars(text.data() + at, text.data() + at + count, value);
    return value;
}

std::optional<double> checked(double value, double maximum)
{
    return value > 0.0 && value <= maximum ? std::optional(value) : std::nullopt;
}
}

std::optional<model::CaptureTime> checkedTime(int year, int month, int day, int hour, int minute, int second)
{
    using namespace std::chrono;
    const year_month_day date{std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))};
    if (year < 1900 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31 || !date.ok() ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return std::nullopt;
    return model::CaptureTime{local_days(date) + hours(hour) + minutes(minute) + seconds(second), std::nullopt};
}

std::optional<model::CaptureTime> parseCaptureTime(std::string_view time, std::string_view utc_offset)
{
    if (!hasShape(time, "dddd:dd:dd dd:dd:dd"))
        return std::nullopt;
    auto result = checkedTime(number(time, 0, 4), number(time, 5, 2), number(time, 8, 2), number(time, 11, 2),
        number(time, 14, 2), number(time, 17, 2));
    if (result && (hasShape(utc_offset, "+dd:dd") || hasShape(utc_offset, "-dd:dd")))
    {
        const int hours = number(utc_offset, 1, 2), minutes = number(utc_offset, 4, 2);
        if (hours <= MAX_OFFSET_HOURS && minutes < 60)
            result->utc_offset = std::chrono::minutes((hours * 60 + minutes) * (utc_offset[0] == '-' ? -1 : 1));
    }
    return result;
}

std::optional<int32_t> checkedIso(int64_t iso)
{
    return iso > 0 && iso <= MAX_ISO ? std::optional(int32_t(iso)) : std::nullopt;
}

std::optional<double> checkedShutter(double seconds) { return checked(seconds, MAX_SHUTTER_SECONDS); }
std::optional<double> checkedAperture(double f_number) { return checked(f_number, MAX_APERTURE); }
std::optional<double> checkedFocalLength(double millimetres) { return checked(millimetres, MAX_FOCAL_LENGTH); }
}
