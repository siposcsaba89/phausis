#include <mosaic_noise.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <iterator>
#include <span>
#include <vector>
#include <color/mosaic.h>

namespace render
{
namespace
{
constexpr float LEAST_ISO = 800.0f;
constexpr int32_t BLOCK = 16; /// green pixels of every other row
constexpr size_t GROUPS = 12; /// of blocks with a similar brightness
constexpr size_t LEAST_BLOCKS = 500, LEAST_IN_GROUP = 20;
constexpr size_t FLATTEST = 10; /// one of so many
constexpr float SHARE_OF_FLATTEST = 1.12f; /// their variance is by chance below the one of the noise
constexpr float BRIGHTEST = 0.8f;
constexpr size_t PARTS = 8;
/// Cameras were between 0.37 and 1.5 times the estimate, and sensors with two gains at 0.02 times its offset.
constexpr float LEAST_SCALE = 0.2f, MOST_SCALE = 2.0f, LEAST_OFFSET = 0.02f, MOST_OFFSET = 4.0f;

struct Block
{
    float brightness;
    float variance;
};

std::vector<Block> blocksOf(const color::SampleReader & samples, int32_t first_green, int32_t width, int32_t first_row, int32_t last_row)
{
    const int32_t columns = (width - first_green) / 2, blocks = (columns - 1) / BLOCK;
    const size_t greens_in_row = size_t(columns);
    std::vector<float> row(greens_in_row * 2), above(greens_in_row), below(greens_in_row);
    const auto read = [&](int32_t y, std::vector<float> & greens) {
        samples.read(first_green, 2 * y, std::span(row).first(greens_in_row * 2 - 1));
        for (size_t x = 0; x < greens.size(); ++x)
            greens[x] = row[2 * x];
    };
    std::vector<Block> result;
    result.reserve(size_t(last_row - first_row) * size_t(blocks));
    std::vector<float> sums(static_cast<size_t>(blocks)), squares(sums.size());
    for (int32_t block_row = first_row; block_row < last_row; ++block_row)
    {
        std::ranges::fill(sums, 0.0f);
        std::ranges::fill(squares, 0.0f);
        read(block_row * BLOCK, above);
        for (int32_t y = 1; y <= BLOCK; ++y)
        {
            read(block_row * BLOCK + y, below);
            for (int32_t block = 0; block < blocks; ++block)
                for (int32_t x = block * BLOCK; x < (block + 1) * BLOCK; ++x)
                {
                    const size_t i = size_t(x);
                    const float down = above[i] - below[i + 1], up = above[i + 1] - below[i];
                    sums[size_t(block)] += above[i];
                    squares[size_t(block)] += down * down + up * up;
                }
            std::swap(above, below);
        }
        constexpr float COUNT = float(BLOCK * BLOCK);
        for (size_t block = 0; block < sums.size(); ++block)
            if (const float brightness = sums[block] / COUNT; brightness < BRIGHTEST && squares[block] > 0.0f)
                result.push_back({brightness, squares[block] / (4.0f * COUNT)});
    }
    return result;
}

/// The line through the points that has no negative part, each point weighed by its own size.
model::SensorNoise lineThrough(const std::vector<Block> & points)
{
    double xx = 0.0, x1 = 0.0, one = 0.0, xy = 0.0, y1 = 0.0;
    for (const Block & point : points)
    {
        const double variance = std::max(double(point.variance), 1e-9), x = point.brightness / variance, weight = 1.0 / variance;
        xx += x * x;
        x1 += x * weight;
        one += weight * weight;
        xy += x;
        y1 += weight;
    }
    const double divisor = xx * one - x1 * x1;
    const double scale = divisor > 0.0 ? (xy * one - y1 * x1) / divisor : 0.0;
    const double offset = divisor > 0.0 ? (y1 * xx - xy * x1) / divisor : 0.0;
    if (scale <= 0.0)
        return {0.0f, float(y1 / one)};
    if (offset < 0.0)
        return {float(xy / xx), 0.0f};
    return {float(scale), float(offset)};
}
}

model::SensorNoise measuredNoise(const color::SampleReader & samples, const color::MosaicInfo & mosaic, const color::Rect2i & area,
    float iso, const model::SensorNoise & estimate)
{
    if (iso < LEAST_ISO || mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS)
        return estimate;
    const int32_t first_green = color::colourAt(mosaic, 0, 0) == 1 ? 0 : 1;
    const int32_t rows = (area.h / 2 - 1) / BLOCK;
    if (rows < int32_t(PARTS) || area.w < 4 * BLOCK)
        return estimate;
    std::array<std::future<std::vector<Block>>, PARTS> work;
    for (size_t part = 0; part < PARTS; ++part)
        work[part] = std::async(std::launch::async, blocksOf, std::cref(samples), first_green, area.w, int32_t(size_t(rows) * part / PARTS),
            int32_t(size_t(rows) * (part + 1) / PARTS));
    std::vector<Block> blocks;
    for (auto & part : work)
        std::ranges::copy(part.get(), std::back_inserter(blocks));
    if (blocks.size() < LEAST_BLOCKS)
        return estimate;
    std::ranges::sort(blocks, {}, &Block::brightness);

    std::vector<Block> points;
    for (size_t group = 0; group < GROUPS; ++group)
    {
        const size_t first = blocks.size() * group / GROUPS, count = blocks.size() * (group + 1) / GROUPS - first;
        if (count < LEAST_IN_GROUP)
            continue;
        const auto members = std::span(blocks).subspan(first, count);
        const auto flat = members.first(std::max<size_t>(count / FLATTEST, 1));
        std::ranges::nth_element(members, members.begin() + ptrdiff_t(flat.size()), {}, &Block::variance);
        double brightness = 0.0, variance = 0.0;
        for (const Block & block : flat)
        {
            brightness += block.brightness;
            variance += block.variance;
        }
        points.push_back({float(brightness / double(flat.size())), SHARE_OF_FLATTEST * float(variance / double(flat.size()))});
    }
    const model::SensorNoise line = lineThrough(points);
    const float scale = std::clamp(line.scale, LEAST_SCALE * estimate.scale, MOST_SCALE * estimate.scale);
    if (line.offset <= 0.0f) // nothing in the photo is dark enough
        return {scale, estimate.offset * scale / estimate.scale};
    return {scale, std::clamp(line.offset, LEAST_OFFSET * estimate.offset, MOST_OFFSET * estimate.offset)};
}
}
