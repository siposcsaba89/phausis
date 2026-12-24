#include <algorithm>
#include <gtest/gtest.h>
#include <logic/histogram.h>
#include <logic/photo_counts.h>
#include "text_support.h"

using namespace desktop;

namespace
{
model::RenderStatistics hills(uint32_t height)
{
    model::RenderStatistics statistics;
    for (size_t channel = 0; channel < 3; ++channel)
        for (int bin = 40; bin < 120; ++bin)
            statistics.histogram[channel][size_t(bin) + channel * 40] = height * (channel == 1 ? 4 : 1);
    return statistics;
}
}

TEST(Histogram, ClippedPixelsDoNotFlattenTheRest)
{
    model::RenderStatistics statistics = hills(100);
    const HistogramShape shape = shapeOf(statistics);
    EXPECT_FLOAT_EQ(*std::ranges::max_element(shape.heights[1]), 1.0f);
    EXPECT_NEAR(*std::ranges::max_element(shape.heights[0]), 0.5f, 0.01f);
    EXPECT_EQ(shape.heights[0].front(), 0.0f);
    statistics.histogram[0][255] = statistics.histogram[2][0] = 1'000'000;
    EXPECT_EQ(shapeOf(statistics), shape);
    EXPECT_EQ(shapeOf({}), HistogramShape());
}

TEST(Histogram, HasTheSameShapeForEverySizeOfThePicture)
{
    const HistogramShape small = shapeOf(hills(10));
    const HistogramShape large = shapeOf(hills(1000));
    for (size_t i = 0; i < HistogramShape::POINTS; ++i)
        EXPECT_NEAR(small.heights[2][i], large.heights[2][i], 1e-5f);
}

TEST(PhotoCounts, ZoomingKeepsTheNumbersOfTheWholePhoto)
{
    const auto look = [](float exposure, model::Rect region) {
        model::EditState state;
        state.tone.exposure = exposure;
        model::RenderRequest request;
        request.state = std::make_shared<const model::EditState>(state);
        request.region = region;
        return request;
    };
    const auto counted = [](uint32_t pixels) {
        model::RenderStatistics statistics;
        statistics.histogram[0][100] = pixels;
        return statistics;
    };
    const model::Rect part{0.2f, 0.2f, 0.5f, 0.5f};
    PhotoCounts counts;
    const auto shown = [&] { return counts.current() ? counts.current()->histogram[0][100] : 0; };
    EXPECT_TRUE(counts.needsWhole(look(0.0f, part), true));
    counts.addShown(look(0.0f, {}), counted(1));
    counts.addShown(look(0.0f, {}), counted(2));
    EXPECT_EQ(shown(), 2u);
    counts.addShown(look(0.0f, part), counted(3));
    counts.addSmall(look(0.0f, {}), counted(4), false);
    EXPECT_EQ(shown(), 2u);
    EXPECT_FALSE(counts.needsWhole(look(0.0f, part), false));

    EXPECT_TRUE(counts.needsWhole(look(1.0f, part), true));
    counts.addSmall(look(1.0f, {}), counted(9), true);
    EXPECT_FALSE(counts.needsWhole(look(1.0f, part), true));
    EXPECT_TRUE(counts.needsWhole(look(1.0f, part), false));
    counts.addSmall(look(1.0f, {}), counted(5), false);
    counts.addShown(look(1.0f, {}), counted(6));
    EXPECT_EQ(shown(), 5u);
    counts.toggleArea();
    EXPECT_EQ(shown(), 6u);
    EXPECT_FALSE(counts.needsWhole(look(2.0f, part), false));
    counts.clear();
    EXPECT_FALSE(counts.current());
}

TEST(Histogram, ShareOfBlackPixels)
{
    model::RenderStatistics statistics;
    for (auto & counts : statistics.histogram)
        counts[100] = 1000;
    EXPECT_EQ(blackShare(statistics), 0.0f);
    EXPECT_EQ(blackShare({}), 0.0f);
    statistics.histogram[2][100] = 900;
    statistics.histogram[2][0] = 100;
    EXPECT_FLOAT_EQ(blackShare(statistics), 0.1f);
    EXPECT_EQ(shareText(ENGLISH, 0.0f), "0%");
    EXPECT_EQ(shareText(ENGLISH, 0.0001f), "<0.1%");
    EXPECT_EQ(shareText(ENGLISH, 0.034f), "3.4%");
    EXPECT_EQ(shareText(ENGLISH, 0.0996f), "10%");
}
