#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace model
{
struct CaptureTime
{
    std::chrono::local_seconds local; /// as shown by the clock of the camera
    std::optional<std::chrono::minutes> utc_offset;

    bool operator==(const CaptureTime &) const = default;
};

struct Metadata
{
    std::string make;
    std::string model;
    std::optional<std::string> picture_style;
    std::string lens;
    std::optional<CaptureTime> capture_time;
    std::optional<int32_t> iso;
    std::optional<double> shutter_seconds;
    std::optional<double> aperture; /// f-number
    std::optional<double> focal_length; /// millimetres, as written on the lens

    bool operator==(const Metadata &) const = default;
};
}
