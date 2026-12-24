#include "jpeg_preview.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include "core/picture_tools.h"

namespace core
{
namespace
{
constexpr size_t CHANNELS = 3;

model::Image partOf(model::Image image, const model::Rect & region)
{
    const auto edge = [](float share, int32_t side) { return std::clamp(int32_t(std::lround(double(share) * side)), 0, side); };
    const int32_t left = std::min(edge(region.x, image.size.width), image.size.width - 1);
    const int32_t top = std::min(edge(region.y, image.size.height), image.size.height - 1);
    const model::Size size{std::max(edge(region.x + region.width, image.size.width) - left, 1),
        std::max(edge(region.y + region.height, image.size.height) - top, 1)};
    if (size == image.size)
        return image;
    model::Image part{size, image.format, {}};
    part.pixels.reserve(size_t(size.width) * size.height * CHANNELS);
    for (int32_t y = 0; y < size.height; ++y)
    {
        const auto row = image.pixels.begin() + std::ptrdiff_t((size_t(top + y) * image.size.width + left) * CHANNELS);
        part.pixels.insert(part.pixels.end(), row, row + std::ptrdiff_t(size.width * CHANNELS));
    }
    return part;
}

model::RenderStatistics statisticsOf(const model::Image & image)
{
    model::RenderStatistics statistics;
    size_t clipped = 0;
    for (size_t i = 0; i < image.pixels.size(); i += CHANNELS)
    {
        bool is_clipped = false;
        for (size_t c = 0; c < CHANNELS; ++c)
        {
            const size_t value = size_t(image.pixels[i + c]);
            ++statistics.histogram[c][value];
            is_clipped |= value == 0 || value == 255;
        }
        clipped += is_clipped;
    }
    statistics.clipped_share = float(double(clipped) / double(std::max<size_t>(image.pixels.size() / CHANNELS, 1)));
    return statistics;
}
}

model::Result<model::RenderResult> readJpegPart(model::PhotoSource & source, const model::PhotoId & photo,
    const model::PhotoInfo & info, const model::Rect & region, int32_t longest_side)
{
    const model::Size stored = info.sensor.size;
    const double part = std::max(region.width, region.height);
    const double scale = longest_side / std::max(part * std::min(stored.width, stored.height), 1.0);
    const int32_t enough = int32_t(std::min(double(stored.width), std::ceil(scale * stored.width)));
    return source.readPreview(photo, enough).transform([&](model::Image && image) {
        model::RenderResult result;
        result.image = reduced(partOf(upright(std::move(image), info.orientation), region), longest_side);
        result.statistics = statisticsOf(result.image);
        return result;
    });
}
}
