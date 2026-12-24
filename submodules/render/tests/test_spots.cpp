#include <cmath>
#include <random>
#include <gtest/gtest.h>
#include <color/mosaic.h>
#include "source_search.h"

namespace
{
const model::Size SIZE{1200, 800};

/// Grey surfaces with noise, and the light at each place.
render::ReadSamples samplesOf(std::function<float(int32_t x, int32_t y)> light)
{
    return [=](const render::PixelRect & area) {
        EXPECT_TRUE(area.x >= 0 && area.y >= 0 && area.x + area.width <= SIZE.width && area.y + area.height <= SIZE.height);
        std::vector<float> samples;
        for (int32_t y = area.y; y < area.y + area.height; ++y)
            for (int32_t x = area.x; x < area.x + area.width; ++x)
            {
                std::minstd_rand random(uint32_t(y * SIZE.width + x) * 7919u + 13u);
                random.discard(3);
                samples.push_back(light(x, y) + 0.004f * (float(random() % 1000) / 1000.0f - 0.5f));
            }
        return samples;
    };
}

model::Spot spotAt(float x, float y, float radius)
{
    return {{x / SIZE.width, y / SIZE.height}, radius / SIZE.width, {x / SIZE.width, y / SIZE.height}};
}

const color::MosaicInfo BAYER{.pattern = color::MosaicInfo::PATTERN_RGGB};
const color::MosaicInfo XTRANS{.pattern = color::MosaicInfo::PATTERN_XTRANS, .xtrans{
    1, 0, 1, 1, 2, 1, 2, 1, 2, 0, 1, 0, 1, 0, 1, 1, 2, 1, 1, 2, 1, 1, 0, 1, 0, 1, 0, 2, 1, 2, 1, 2, 1, 1, 0, 1}};

Eigen::Vector2f sourceOf(const model::Spots & spots, size_t index, const render::ReadSamples & samples,
    const color::MosaicInfo & mosaic = BAYER)
{
    const model::Point found = render::findSource(spots, index, SIZE, mosaic, samples);
    return {found.x * SIZE.width, found.y * SIZE.height};
}
}

TEST(FindSource, FollowsAnEdge)
{
    const auto samples = samplesOf([](int32_t x, int32_t y) { return float(y) + 0.5f > 400.0f + 0.5f * float(x - 600) ? 0.1f : 0.6f; });
    const Eigen::Vector2f found = sourceOf({spotAt(600, 400, 14)}, 0, samples) - Eigen::Vector2f(600, 400);
    EXPECT_GT(found.norm(), 28.0f);
    EXPECT_NEAR(found.y(), 0.5f * found.x(), 2.0f);
}

TEST(FindSource, FollowsAnEdgeOnXTrans)
{
    const auto samples = samplesOf([](int32_t x, int32_t y) {
        const float light = float(y) + 0.5f > 400.0f + 0.5f * float(x - 600) ? 0.1f : 0.6f;
        return light * std::array{0.4f, 1.0f, 0.6f}[size_t(color::colourAt(XTRANS, x, y))];
    });
    const Eigen::Vector2f found = sourceOf({spotAt(600, 400, 14)}, 0, samples, XTRANS) - Eigen::Vector2f(600, 400);
    EXPECT_GT(found.norm(), 28.0f);
    EXPECT_NEAR(found.y(), 0.5f * found.x(), 3.0f);
}

TEST(FindSource, AvoidsOtherSpotsAndDust)
{
    const auto samples = samplesOf([](int32_t x, int32_t y) {
        const float dust = std::hypot(float(x) - 565.0f, float(y) - 400.0f) < 6.0f ? 0.7f : 1.0f;
        return (0.4f + 0.0001f * float(x)) * dust;
    });
    const model::Spots spots{spotAt(600, 400, 12), spotAt(640, 400, 12)};
    const Eigen::Vector2f found = sourceOf(spots, 0, samples);
    EXPECT_GT((found - Eigen::Vector2f(640, 400)).norm(), 24.0f);
    EXPECT_GT((found - Eigen::Vector2f(565, 400)).norm(), 15.0f);
    EXPECT_EQ(found, sourceOf(spots, 0, samples));
}
