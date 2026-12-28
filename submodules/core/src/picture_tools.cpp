#include "core/picture_tools.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>
#include <color/srgb.h>

namespace core
{
namespace
{
constexpr size_t CHANNELS = 3;
constexpr std::byte BLACK{20};

struct Share
{
    int32_t from;
    float weight;
};

/// The parts of the old pixels that make each new one.
std::vector<std::vector<Share>> shares(int32_t old_side, int32_t new_side)
{
    std::vector<std::vector<Share>> result(static_cast<size_t>(new_side));
    const double step = double(old_side) / new_side;
    for (int32_t i = 0; i < new_side; ++i)
    {
        const double start = i * step;
        const double end = std::min(double(old_side), (i + 1) * step);
        for (int32_t from = int32_t(start); from < old_side && from < end; ++from)
        {
            const double covered = std::min(end, from + 1.0) - std::max(start, double(from));
            if (covered > 1e-6)
                result[size_t(i)].push_back({from, float(covered / (end - start))});
        }
    }
    return result;
}

model::Image resized(const model::Image & image, model::Size size)
{
    const auto columns = shares(image.size.width, size.width);
    const auto rows = shares(image.size.height, size.height);
    const size_t old_row = size_t(image.size.width) * CHANNELS;
    const size_t new_row = size_t(size.width) * CHANNELS;
    model::Image result{size, image.format, std::vector<std::byte>(new_row * size.height)};
    std::vector<float> sums(old_row);
    for (size_t y = 0; y < rows.size(); ++y)
    {
        std::ranges::fill(sums, 0.0f);
        for (const Share & row : rows[y])
        {
            const std::byte * in = image.pixels.data() + row.from * old_row;
            for (size_t i = 0; i < old_row; ++i)
                sums[i] += row.weight * float(in[i]);
        }
        std::byte * out = result.pixels.data() + y * new_row;
        for (const std::vector<Share> & column : columns)
        {
            float colour[CHANNELS] = {};
            for (const Share & share : column)
                for (size_t c = 0; c < CHANNELS; ++c)
                    colour[c] += share.weight * sums[share.from * CHANNELS + c];
            for (const float value : colour)
                *out++ = std::byte(std::clamp(int(value + 0.5f), 0, 255));
        }
    }
    return result;
}
}

model::Image upright(model::Image image, color::Orientation orientation)
{
    if (orientation == color::Orientation::Normal)
        return image;
    const color::Geometry geometry{{image.size.width, image.size.height}, orientation};
    const Eigen::Vector2i size = geometry.imageSize();
    model::Image result{{size.x(), size.y()}, image.format, std::vector<std::byte>(image.pixels.size())};
    const auto placeOf = [&](int32_t x, int32_t y) {
        const Eigen::Vector2f place = geometry.imageToSensor({(float(x) + 0.5f) / float(size.x()),
                                                              (float(y) + 0.5f) / float(size.y())});
        const int32_t column = std::clamp(int32_t(place.x() * float(image.size.width)), 0, image.size.width - 1);
        const int32_t row = std::clamp(int32_t(place.y() * float(image.size.height)), 0, image.size.height - 1);
        return (std::ptrdiff_t(row) * image.size.width + column) * std::ptrdiff_t(CHANNELS);
    };
    const std::ptrdiff_t start = placeOf(0, 0);
    const std::ptrdiff_t right = size.x() > 1 ? placeOf(1, 0) - start : 0;
    const std::ptrdiff_t down = size.y() > 1 ? placeOf(0, 1) - start : 0;
    std::byte * out = result.pixels.data();
    for (int32_t y = 0; y < size.y(); ++y)
        for (int32_t x = 0; x < size.x(); ++x)
            out = std::copy_n(image.pixels.data() + start + y * down + x * right, CHANNELS, out);
    return result;
}

model::Image withoutBars(model::Image image)
{
    const auto [width, height] = image.size;
    const int32_t bar = (height - width * 2 / 3 + 1) / 2;
    if (height <= 0 || width * 3 != height * 4 || bar < 2)
        return image;
    const size_t row = size_t(width) * CHANNELS;
    // The last row of a bar has some light of the photo.
    const auto dark = std::span(image.pixels).first(row * size_t(bar - 1));
    const auto below = std::span(image.pixels).last(dark.size());
    const auto is_black = [](std::byte value) { return value < BLACK; };
    if (!std::ranges::all_of(dark, is_black) || !std::ranges::all_of(below, is_black))
        return image;
    const auto start = image.pixels.begin() + std::ptrdiff_t(row) * bar;
    return {{width, height - 2 * bar}, image.format, {start, image.pixels.end() - std::ptrdiff_t(row) * bar}};
}

model::Image reduced(model::Image image, int32_t longest_side)
{
    const double scale = double(longest_side) / std::max({image.size.width, image.size.height, 1});
    if (scale >= 1.0)
        return image;
    const auto side = [scale](int32_t old) { return std::max(1, int32_t(std::lround(old * scale))); };
    return resized(image, {side(image.size.width), side(image.size.height)});
}

model::Image halved(const model::Image & image)
{
    return resized(image, {(image.size.width + 1) / 2, (image.size.height + 1) / 2});
}

model::Image srgbFromAdobe(model::Image image)
{
    constexpr size_t STEPS = 1 << 14; // a step is less than one of the 255 values, also near black
    static const auto linear = [] {
        std::array<float, 256> table;
        for (size_t i = 0; i < table.size(); ++i)
            table[i] = std::pow(float(i) / 255.0f, 563.0f / 256.0f);
        return table;
    }();
    static const auto encoded = [] {
        std::array<std::byte, STEPS + 1> table;
        for (size_t i = 0; i < table.size(); ++i)
            table[i] = std::byte(std::lround(color::srgbEncode(float(i) / STEPS) * 255.0f));
        return table;
    }();
    const auto encode = [](float value) { return encoded[size_t(std::clamp(value, 0.0f, 1.0f) * STEPS + 0.5f)]; };
    for (size_t i = 0; i + CHANNELS <= image.pixels.size(); i += CHANNELS)
    {
        std::byte * pixel = image.pixels.data() + i;
        const float red = linear[size_t(pixel[0])], green = linear[size_t(pixel[1])], blue = linear[size_t(pixel[2])];
        pixel[0] = encode(1.3982833f * red - 0.3982833f * green);
        pixel[1] = encode(green);
        pixel[2] = encode(1.0429383f * blue - 0.0429383f * green);
    }
    return image;
}
}
