#include <gtest/gtest.h>
#include <color/levels.h>

namespace
{
const color::MosaicInfo RGGB{.pattern = color::MosaicInfo::PATTERN_RGGB, .data_format = color::SampleType::UInt16};
const int32_t WIDTH = 1000, HEIGHT = 1600;

color::LinearizationInfo testLevels()
{
    return {.black_level = 512.0f, .white_level = 16000.0f, .active_area = {0, 0, WIDTH, HEIGHT}};
}
}

TEST(ClipLevel, IsWhereTheSensorClips)
{
    const auto level = [](uint16_t clip, int32_t clipped, int32_t hot, uint16_t brightest = 8968) {
        std::vector<uint16_t> samples(size_t(WIDTH) * HEIGHT);
        for (int32_t y = 0, i = 0; y < HEIGHT; ++y)
            for (int32_t x = 0; x < WIDTH; ++x, ++i)
                samples[size_t(i)] = x < clipped ? clip : i % 997 == 0 && i / 997 < hot ? 16383 : uint16_t(1000 + i % 997 * (brightest - 1000) / 996);
        return color::clipLevel(RGGB, testLevels(), std::as_bytes(std::span(samples)), WIDTH);
    };
    EXPECT_EQ(level(16300, 100, 0), 16300.0f);
    EXPECT_EQ(level(15000, 100, 0), 15000.0f) << "below the white level";
    EXPECT_EQ(level(0, 0, 0), 16000.0f) << "nothing is clipped";
    EXPECT_EQ(level(0, 0, 0, 15000), 16000.0f) << "bright, but nothing is clipped";
    EXPECT_EQ(level(0, 0, 3), 16000.0f) << "hot pixels alone";
    EXPECT_NEAR(level(15000, 100, 3), 15000.0f, 1.0f) << "few hot pixels above the clipped ones";
    EXPECT_NEAR(level(15000, 100, 48), 15000.0f, 1.0f) << "many hot pixels above the clipped ones";
}

TEST(SampleReader, TakesTheBlackOfEachPlace)
{
    color::LinearizationInfo levels{.white_level = 5000.0f, .active_area = {1, 1, 4, 3}};
    color::setBlack(levels, {.pattern_columns = 2, .pattern_rows = 2, .pattern = {100, 110, 120, 130}, .columns = {0, 1, 2, 5}, .rows = {4, 0, 2}});
    ASSERT_TRUE(color::areUsable(levels));
    EXPECT_FLOAT_EQ(levels.black_level, 119.0f);
    const float range = 5000.0f - 139.0f;
    std::vector<uint16_t> samples(6 * 5);
    const std::vector<float> columns{0, 1, 2, 5}, rows{4, 0, 2}, pattern{100, 110, 120, 130};
    for (size_t y = 0; y < 3; ++y)
        for (size_t x = 0; x < 4; ++x)
            samples[(y + 1) * 6 + x + 1] = uint16_t(pattern[y % 2 * 2 + x % 2] + columns[x] + rows[y] + 1000.0f);
    samples[2 * 6 + 1] = 5000;
    const color::SampleReader reader(RGGB, levels, std::as_bytes(std::span(samples)), 6);
    for (int32_t y = 0; y < 3; ++y)
    {
        std::array<float, 3> values;
        reader.read(1, y, values);
        for (const float value : values)
            EXPECT_NEAR(value, 1000.0f / range, 1e-6f);
    }
    std::array<float, 1> clipped;
    reader.read(0, 1, clipped);
    EXPECT_NEAR(clipped[0], 1.0f, 1e-6f);

    levels.black_offsets.rows.pop_back();
    EXPECT_FALSE(color::areUsable(levels));
}
