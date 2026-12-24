#include <cmath>
#include <random>
#include <gtest/gtest.h>
#include "source_search.h"
#include "spot_plan.h"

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

Eigen::Vector2f sourceOf(const model::Spots & spots, size_t index, const render::ReadSamples & samples)
{
    const model::Point found = render::findSource(spots, index, SIZE, samples);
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

TEST(FindSource, WorksInTheCornersAndForEverySize)
{
    const auto samples = samplesOf([](int32_t, int32_t) { return 0.3f; });
    for (const float radius : {0.6f, 5.0f, 36.0f})
        for (const Eigen::Vector2f corner : {Eigen::Vector2f(0, 0), {1200, 800}, {1199, 3}})
        {
            const Eigen::Vector2f found = sourceOf({spotAt(corner.x(), corner.y(), radius)}, 0, samples);
            EXPECT_GE((found - corner).norm(), radius) << radius;
            EXPECT_TRUE(found.x() >= radius && found.y() >= radius && found.x() <= 1200 - radius && found.y() <= 800 - radius) << radius;
        }
}

TEST(SpotPlan, GroupsSpotsThatTouchAndRepairsSourcesFirst)
{
    model::Spots spots{spotAt(300, 300, 10), spotAt(360, 300, 10), spotAt(900, 300, 10)};
    spots[0].source = spots[1].centre;
    spots[1].source = {500.0f / SIZE.width, 300.0f / SIZE.height};
    spots[2].source = {900.0f / SIZE.width, 400.0f / SIZE.height};
    const auto groups = render::planSpots(spots, SIZE);
    ASSERT_EQ(groups.size(), 2u);
    ASSERT_EQ(groups[0].size(), 2u);
    EXPECT_EQ(groups[0][0].across, 140);
    EXPECT_EQ(groups[0][1].across, 60);
    EXPECT_EQ(groups[1][0].down, 100);
}
