#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace model
{
struct Size
{
    int32_t width = 0;
    int32_t height = 0;

    bool operator==(const Size &) const = default;
};

/// 0 to 1 of an image or of the active area of the sensor.
struct Point
{
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Point &) const = default;
};

/// 0 to 1 of the image.
struct Rect
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 1.0f;
    float height = 1.0f;

    bool operator==(const Rect &) const = default;
};

enum class OutputFormat
{
    Rgb8,
    Rgba8,
    Rgb16
};

/// Rows are packed without padding.
struct Image
{
    Size size;
    OutputFormat format = OutputFormat::Rgb8;
    std::vector<std::byte> pixels;
};
}
