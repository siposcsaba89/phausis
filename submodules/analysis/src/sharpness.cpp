#include "sharpness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace analysis
{
namespace
{
const int BLOCK_SIDE = 32;
const int FAR = 4;
const float CLIPPED = 0.97f;
const float MIN_LEVEL = 0.002f;
const size_t NOISE_GROUPS = 16;
const float NOISE_MARGIN = 1.3f;
const float MIN_SIGNAL_TO_NOISE = 10.0f;
const float MIN_CONTRAST = 0.1f;
const float BEST_SHARE = 0.01f;

struct Block
{
    float level = 0.0f;
    std::array<float, 2> near{}; /// mean squared difference between neighbours, for both directions
    std::array<float, 2> far{}; /// the same between cells FAR apart
};

std::optional<Block> measureBlock(const SensorCells & cells, int left, int top)
{
    const ptrdiff_t width = cells.size.width;
    const std::array<ptrdiff_t, 2> steps{1, width};
    Block block;
    for (int y = top; y < top + BLOCK_SIDE; ++y)
    {
        const float * row = cells.green.data() + y * width + left;
        for (int x = 0; x < BLOCK_SIDE; ++x)
        {
            const float value = row[x];
            if (value >= CLIPPED)
                return std::nullopt;
            block.level += value;
            for (size_t i = 0; i < steps.size(); ++i)
            {
                const float near = row[x + steps[i]] - value, far = row[x + steps[i] * FAR] - value;
                block.near[i] += near * near;
                block.far[i] += far * far;
            }
        }
    }
    const float count = float(BLOCK_SIDE * BLOCK_SIDE);
    block.level /= count;
    for (size_t i = 0; i < steps.size(); ++i)
    {
        block.near[i] /= count;
        block.far[i] /= count;
    }
    return block;
}

/// Noise depends on the brightness. The smoothest blocks of each brightness show nothing else.
/// Sorts the blocks by brightness and returns what noise adds to the squared differences in each of them.
std::vector<float> measureNoise(std::vector<Block> & blocks)
{
    std::ranges::sort(blocks, {}, &Block::level);
    std::vector<float> noise(blocks.size());
    for (size_t group = 0; group < NOISE_GROUPS; ++group)
    {
        const size_t begin = blocks.size() * group / NOISE_GROUPS, end = blocks.size() * (group + 1) / NOISE_GROUPS;
        if (begin == end)
            continue;
        std::vector<float> differences;
        for (size_t i = begin; i < end; ++i)
            differences.push_back(std::min(blocks[i].near[0], blocks[i].near[1]) / std::max(blocks[i].level, MIN_LEVEL));
        const auto smooth = differences.begin() + ptrdiff_t(differences.size() / 10);
        std::ranges::nth_element(differences, smooth);
        for (size_t i = begin; i < end; ++i)
            noise[i] = *smooth * NOISE_MARGIN * std::max(blocks[i].level, MIN_LEVEL);
    }
    /// Groups without a smooth block are too high. Noise grows with the brightness, but not faster than it.
    for (size_t i = blocks.size() - 1; i > 0; --i)
        noise[i - 1] = std::min(noise[i - 1], noise[i]);
    for (size_t i = 1; i < blocks.size(); ++i)
        noise[i] = std::min(noise[i], noise[i - 1] * std::max(blocks[i].level, MIN_LEVEL) /
            std::max(blocks[i - 1].level, MIN_LEVEL));
    return noise;
}

/// How much of a change over FAR cells happens between two neighbours. Contrast and exposure cancel out.
float blockSharpness(const Block & block, float noise)
{
    std::optional<float> result;
    for (size_t i = 0; i < block.near.size(); ++i)
    {
        const float far = block.far[i] - noise;
        const float min_contrast = MIN_CONTRAST * block.level;
        if (far < noise * MIN_SIGNAL_TO_NOISE || far < min_contrast * min_contrast)
            continue;
        const float sharpness = std::clamp((block.near[i] - noise) / far, 0.0f, 1.0f);
        result = std::min(result.value_or(1.0f), sharpness);
    }
    return result.value_or(0.0f);
}
}

std::optional<float> measureSharpness(const SensorCells & cells)
{
    std::vector<Block> blocks;
    size_t count = 0;
    for (int top = BLOCK_SIDE; top + BLOCK_SIDE + FAR <= cells.size.height; top += BLOCK_SIDE)
        for (int left = BLOCK_SIDE; left + BLOCK_SIDE + FAR <= cells.size.width; left += BLOCK_SIDE)
        {
            ++count;
            if (const auto block = measureBlock(cells, left, top))
                blocks.push_back(*block);
        }
    if (blocks.empty())
        return std::nullopt;

    const std::vector<float> noise = measureNoise(blocks);
    std::vector<float> sharpness(blocks.size());
    std::ranges::transform(blocks, noise, sharpness.begin(), blockSharpness);
    std::ranges::sort(sharpness, std::greater());
    const size_t wanted = std::max<size_t>(1, size_t(float(count) * BEST_SHARE));
    float sum = 0.0f;
    for (size_t i = 0; i < std::min(wanted, sharpness.size()); ++i)
        sum += sharpness[i];
    return 100.0f * sum / float(wanted);
}
}
