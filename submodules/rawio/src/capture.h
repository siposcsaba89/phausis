#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <model/metadata.h>

namespace rawio
{
/// Values from files are not trusted. What makes no sense counts as missing.
std::optional<model::CaptureTime> checkedTime(int year, int month, int day, int hour, int minute, int second);
std::optional<model::CaptureTime> parseCaptureTime(std::string_view time, std::string_view utc_offset);
std::optional<int32_t> checkedIso(int64_t iso);
std::optional<double> checkedShutter(double seconds);
std::optional<double> checkedAperture(double f_number);
std::optional<double> checkedFocalLength(double millimetres);
}
