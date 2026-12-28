#include <gtest/gtest.h>
#include <core/picture_tools.h>

using namespace core;

namespace
{
model::Image numbered(model::Size size)
{
    model::Image image{size, model::OutputFormat::Rgb8, {}};
    for (int i = 0; i < size.width * size.height; ++i)
        image.pixels.insert(image.pixels.end(), 3, std::byte(i));
    return image;
}

std::vector<int> values(const model::Image & image)
{
    std::vector<int> result;
    for (size_t i = 0; i < image.pixels.size(); i += 3)
        result.push_back(int(image.pixels[i]));
    return result;
}
}

TEST(Thumbnail, IsTurnedUpright)
{
    const model::Image turned = upright(numbered({3, 2}), color::Orientation::Rotate90);
    EXPECT_EQ(turned.size, (model::Size{2, 3}));
    EXPECT_EQ(values(turned), (std::vector{3, 0, 4, 1, 5, 2}));
    EXPECT_EQ(values(upright(numbered({3, 2}), color::Orientation::Rotate180)), (std::vector{5, 4, 3, 2, 1, 0}));
}

TEST(Thumbnail, LosesTheBlackBarsOfACamera)
{
    model::Image image{{160, 120}, model::OutputFormat::Rgb8, std::vector(160 * 120 * 3, std::byte(100))};
    EXPECT_EQ(withoutBars(image).size, image.size) << "a photo of 4:3";
    std::fill_n(image.pixels.begin(), 160 * 6 * 3, std::byte(3));
    EXPECT_EQ(withoutBars(image).size, image.size) << "a dark sky";
    std::fill_n(image.pixels.rbegin(), 160 * 6 * 3, std::byte(3));
    const model::Image picture = withoutBars(image);
    EXPECT_EQ(picture.size, (model::Size{160, 106}));
    EXPECT_EQ(picture.pixels, std::vector(160 * 106 * 3, std::byte(100)));
}

TEST(Thumbnail, IsTheMeanOfTheArea)
{
    EXPECT_EQ(values(reduced(numbered({4, 2}), 2)), (std::vector{3, 5}));
    EXPECT_EQ(reduced(numbered({300, 200}), 100).size, (model::Size{100, 67}));
    EXPECT_EQ(reduced(numbered({30, 20}), 100).size, (model::Size{30, 20}));
    EXPECT_EQ(halved(numbered({5, 3})).size, (model::Size{3, 2}));
}

TEST(Thumbnail, ChangesFromAdobeRgbToSrgb)
{
    const auto converted = [](int red, int green, int blue) {
        const auto pixels = srgbFromAdobe({{1, 1}, model::OutputFormat::Rgb8, {std::byte(red), std::byte(green), std::byte(blue)}}).pixels;
        return std::vector{int(pixels[0]), int(pixels[1]), int(pixels[2])};
    };
    EXPECT_EQ(converted(0, 0, 0), (std::vector{0, 0, 0}));
    EXPECT_EQ(converted(255, 255, 255), (std::vector{255, 255, 255}));
    EXPECT_EQ(converted(0, 255, 0), (std::vector{0, 255, 0}));
    const std::vector<int> red = converted(200, 100, 100);
    EXPECT_GT(red[0], 220) << "the same number is a stronger red in Adobe RGB";
    EXPECT_NEAR(red[1], 99, 2);
}
