#include <photo_noise.h>

#include <algorithm>
#include <cmath>
#include <future>
#include <vector>
#include <noise_bands.h>

namespace render
{
namespace
{
using Noise = cvl::DetailNoise;
using Bands = std::array<std::array<float, Noise::BANDS>, Noise::CHANNELS>;

constexpr int32_t BLOCK = 64;
constexpr int32_t BORDER = 62; /// the wavelet reaches so far
constexpr int32_t STEP = 4; /// between the pixels that are read to find flat blocks
constexpr size_t GROUPS = 8; /// of blocks with a similar brightness
constexpr size_t BLOCKS_IN_GROUP = 12;
constexpr size_t FLATTEST = 4;
constexpr float MOST_BLOWN = 0.01f, MOST_BLACK = 0.2f; /// share of the pixels
/// Noise gets weaker from band to band. What is stronger than this share of the finer band is texture.
constexpr std::array<float, Noise::BANDS - 2> MOST_OF_FINER{0.8f, 0.5f, 0.35f, 0.3f};
constexpr std::array<float, Noise::SCALES> MOST_IN_COEFFICIENT{8.0f, 4.0f, 2.0f}; /// the same for the blocks
constexpr float REST = 0.25f; /// of the last measured band, because gradients of the photo are in the rest
constexpr float ROUNDING = 1.0f / (12.0f * 65535.0f * 65535.0f);
constexpr float LEAST_OFFSET = 1e-3f, MOST_OFFSET = 1e-2f; /// before the square root

struct Block
{
    int32_t x, y;
    float brightness;
    float roughness;
};

struct Measured
{
    std::array<double, 3> colour{};
    Bands variances{};
    std::array<Noise::Coefficients, Noise::SCALES> coefficients{}; /// relative to the variance of the brightness
};

std::array<float, 3> colourAt(const ColourSamples & samples, const std::array<float, 3> & multipliers, int32_t x, int32_t y)
{
    const uint16_t * value = &samples.values[(size_t(samples.area.y + y) * samples.per_row + samples.area.x + x) * 3];
    return {value[0] / 65535.0f * multipliers[0], value[1] / 65535.0f * multipliers[1], value[2] / 65535.0f * multipliers[2]};
}

std::vector<Block> findBlocks(const ColourSamples & samples, const std::array<float, 3> & multipliers)
{
    std::vector<Block> blocks;
    constexpr float COUNT = float(BLOCK / STEP * BLOCK / STEP);
    for (int32_t top = BORDER; top + BLOCK + BORDER <= samples.area.h; top += BLOCK)
        for (int32_t left = BORDER; left + BLOCK + BORDER <= samples.area.w; left += BLOCK)
        {
            float sum = 0.0f, squares = 0.0f, blown = 0.0f, black = 0.0f;
            for (int32_t y = top; y < top + BLOCK; y += STEP)
                for (int32_t x = left; x < left + BLOCK; x += STEP)
                {
                    const uint16_t * value = &samples.values[(size_t(samples.area.y + y) * samples.per_row + samples.area.x + x) * 3];
                    blown += std::max({value[0], value[1], value[2]}) == 65535;
                    black += std::min({value[0], value[1], value[2]}) == 0;
                    const std::array<float, 3> colour = colourAt(samples, multipliers, x, y);
                    const float brightness = (colour[0] + 2.0f * colour[1] + colour[2]) / 4.0f;
                    sum += brightness;
                    squares += brightness * brightness;
                }
            const float mean = sum / COUNT;
            if (mean > 0.0f && blown <= MOST_BLOWN * COUNT && black <= MOST_BLACK * COUNT)
                blocks.push_back({left, top, mean, std::max(squares / COUNT - mean * mean, 0.0f) / mean});
        }
    return blocks;
}

Measured measure(const ColourSamples & samples, const std::array<float, 3> & multipliers, const Block & block)
{
    const int32_t side = BLOCK + 2 * BORDER;
    std::array<Plane, 3> channels{Plane(side, side), Plane(side, side), Plane(side, side)};
    Measured result;
    for (int32_t y = 0; y < side; ++y)
        for (int32_t x = 0; x < side; ++x)
        {
            const auto [red, green, blue] = colourAt(samples, multipliers, block.x - BORDER + x, block.y - BORDER + y);
            channels[0](y, x) = (red + 2.0f * green + blue) / 4.0f;
            channels[1](y, x) = red - green;
            channels[2](y, x) = blue - green;
        }
    const auto middle = [](const Plane & plane) { return plane.block(BORDER, BORDER, BLOCK, BLOCK); };
    const double brightness = middle(channels[0]).mean(), red = middle(channels[1]).mean(), blue = middle(channels[2]).mean();
    const double green = brightness - (red + blue) / 4.0;
    result.colour = {green + red, green, green + blue};

    for (size_t channel = 0; channel < channels.size(); ++channel)
    {
        Plane rest = channels[channel];
        auto & bands = result.variances[channel];
        for (size_t band = 0; band + 1 < Noise::BANDS; ++band)
        {
            Plane smooth = smoothed(rest, 1 << band);
            bands[band] = varianceOf(middle(rest - smooth));
            rest = std::move(smooth);
        }
        bands.back() = REST * bands[Noise::BANDS - 2];
        if (channel > 0)
            continue;
        Plane flat = middle(channels[0] - rest);
        float variance = ROUNDING;
        for (const float band : bands)
            variance += band;
        for (Noise::Coefficients & coefficients : result.coefficients)
        {
            coefficients = blockVariance(flat);
            for (float & coefficient : coefficients)
                coefficient /= variance;
            flat = halved(flat);
        }
    }
    return result;
}

/// Independent noise in every pixel, at most as strong as in the profile.
float brightnessVariance(const model::SensorNoise & profile, const std::array<double, 3> & colour, const std::array<float, 3> & multipliers)
{
    constexpr std::array WEIGHTS{0.25f, 0.5f, 0.25f};
    float variance = 0.0f;
    for (size_t i = 0; i < 3; ++i)
        variance += WEIGHTS[i] * WEIGHTS[i] * multipliers[i] * (profile.scale * float(colour[i]) + profile.offset * multipliers[i]);
    return variance;
}
}

cvl::DetailNoise measureNoise(const ColourSamples & samples, const std::array<float, 3> & multipliers,
    const std::optional<model::SensorNoise> & profile)
{
    Noise noise;
    noise.multipliers = multipliers;
    noise.brightness_offset = LEAST_OFFSET;
    for (auto & channel : noise.bands)
        for (auto & band : channel)
            band = {0.0f, 0.0f, 0.0f, ROUNDING};
    for (Noise::Coefficients & coefficients : noise.coefficients)
        coefficients.fill(1.0f);

    std::vector<Block> blocks = findBlocks(samples, multipliers);
    const size_t in_group = blocks.size() / GROUPS;
    if (in_group == 0)
        return noise;
    std::ranges::sort(blocks, {}, &Block::brightness);

    PatchColours colours;
    std::array<std::array<PatchVariances, Noise::BANDS>, Noise::CHANNELS> variances;
    for (Noise::Coefficients & coefficients : noise.coefficients)
        coefficients.fill(0.0f);
    const size_t used = std::min(in_group, BLOCKS_IN_GROUP), flattest = std::min(used, FLATTEST);
    std::vector<std::future<std::vector<Measured>>> work;
    for (size_t group = 0; group < GROUPS; ++group)
    {
        const auto members = std::span(blocks).subspan(group * in_group, in_group);
        std::ranges::partial_sort(members, members.begin() + ptrdiff_t(used), {}, &Block::roughness);
        work.push_back(std::async(std::launch::async, [&, members] {
            std::vector<Measured> measured;
            for (const Block & block : members.first(used))
                measured.push_back(measure(samples, multipliers, block));
            return measured;
        }));
    }
    for (size_t group = 0; group < GROUPS; ++group)
    {
        const std::vector<Measured> measured = work[group].get();
        std::array<double, 3> colour{};
        for (const Measured & one : measured)
            for (size_t i = 0; i < 3; ++i)
                colour[i] += one.colour[i] / double(used);
        colours.row(Eigen::Index(group)) << colour[0], colour[1], colour[2], 1.0;

        Bands bands{};
        float total = 0.0f;
        for (size_t channel = 0; channel < Noise::CHANNELS; ++channel)
        {
            for (size_t band = 0; band + 1 < Noise::BANDS; ++band)
            {
                std::vector<float> values;
                for (const Measured & one : measured)
                    values.push_back(one.variances[channel][band]);
                std::ranges::nth_element(values, values.begin() + ptrdiff_t(used / 2));
                bands[channel][band] = band == 0 ? values[used / 2] : std::min(values[used / 2], MOST_OF_FINER[band - 1] * bands[channel][band - 1]);
            }
            bands[channel].back() = REST * bands[channel][Noise::BANDS - 2];
        }
        for (const float band : bands[0])
            total += band;
        const float most = profile ? brightnessVariance(*profile, colour, multipliers) : total;
        const float share = total > most ? most / total : 1.0f;
        for (size_t channel = 0; channel < Noise::CHANNELS; ++channel)
            for (size_t band = 0; band < Noise::BANDS; ++band)
                variances[channel][band][Eigen::Index(group)] = share * bands[channel][band] + ROUNDING;

        for (size_t i = 0; i < flattest; ++i)
            for (size_t scale = 0; scale < Noise::SCALES; ++scale)
                for (size_t j = 0; j < noise.coefficients[scale].size(); ++j)
                    noise.coefficients[scale][j] += measured[i].coefficients[scale][j] / float(flattest * GROUPS);
    }
    for (size_t scale = 0; scale < Noise::SCALES; ++scale)
        for (float & coefficient : noise.coefficients[scale])
            coefficient = std::min(coefficient, MOST_IN_COEFFICIENT[scale]);

    std::array<float, 4> sum{};
    for (size_t channel = 0; channel < Noise::CHANNELS; ++channel)
        for (size_t band = 0; band < Noise::BANDS; ++band)
        {
            noise.bands[channel][band] = fitVariance(colours, variances[channel][band]);
            for (size_t i = 0; i < sum.size() && channel == 0; ++i)
                sum[i] += noise.bands[channel][band][i];
            noise.bands[channel][band][3] = std::max(noise.bands[channel][band][3], ROUNDING);
        }
    const float slope = sum[0] + sum[1] + sum[2];
    noise.brightness_offset = std::clamp(slope > 0.0f ? sum[3] / slope : MOST_OFFSET, LEAST_OFFSET, MOST_OFFSET);
    return noise;
}
}
