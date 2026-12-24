#include <string_view>
#include <gtest/gtest.h>
#include <logic/screen_matrix.h>

using namespace desktop;

namespace
{
void put(std::vector<uint8_t> & data, uint32_t value)
{
    for (const int shift : {24, 16, 8, 0})
        data.push_back(uint8_t(value >> shift));
}

void put(std::vector<uint8_t> & data, std::string_view text)
{
    data.insert(data.end(), text.begin(), text.end());
}

/// With the primaries of Display P3 for D50 and the gamma 2.2.
std::vector<uint8_t> p3Profile()
{
    constexpr uint32_t VALUES = 128 + 4 + 6 * 12, SIZE = 20;
    std::vector<uint8_t> data(16);
    put(data, "RGB XYZ ");
    data.resize(36);
    put(data, "acsp");
    data.resize(128);
    put(data, 6);
    for (uint32_t i = 0; const char * tag : {"rXYZ", "gXYZ", "bXYZ", "rTRC", "gTRC", "bTRC"})
    {
        put(data, tag);
        put(data, VALUES + i++ * SIZE);
        put(data, SIZE);
    }
    for (const auto & colour : {std::array{0.51512, 0.2412, -0.00105}, {0.29198, 0.69225, 0.04189}, {0.1571, 0.06657, 0.78407}})
    {
        put(data, "XYZ ");
        put(data, 0);
        for (const double value : colour)
            put(data, uint32_t(int32_t(value * 65536.0)));
    }
    for (int i = 0; i < 3; ++i)
    {
        put(data, "curv");
        put(data, 0);
        put(data, 1);
        put(data, 0x02330000);
        put(data, 0);
    }
    return data;
}

void expectP3(const std::optional<ScreenMatrix> & matrix, float tolerance)
{
    const ScreenMatrix expected{0.8225f, 0.1775f, 0.0f, 0.0332f, 0.9668f, 0.0f, 0.0171f, 0.0724f, 0.9105f};
    ASSERT_TRUE(matrix);
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_NEAR((*matrix)[i], expected[i], tolerance) << i;
    for (size_t row = 0; row < 9; row += 3)
        EXPECT_NEAR((*matrix)[row] + (*matrix)[row + 1] + (*matrix)[row + 2], 1.0f, 1e-6f);
}
}

TEST(ScreenColours, AWideScreenIsConvertedAndGreyStaysGrey)
{
    const ScreenConversion wide = chooseConversion({.primaries = DISPLAY_P3}, ScreenChoice::Automatic);
    EXPECT_EQ(wide.source, ScreenSource::OwnData);
    expectP3(wide.matrix, 0.0002f);
    EXPECT_FALSE(chooseConversion({.primaries = DISPLAY_P3}, ScreenChoice::Standard).matrix);
}

TEST(ScreenColours, NothingIsConvertedForAStandardScreenOrBadData)
{
    Primaries swapped = DISPLAY_P3;
    std::swap(swapped.red, swapped.green);
    Primaries small = SRGB;
    small.green = {0.29f, 0.62f};
    Primaries warm = DISPLAY_P3;
    warm.white = {0.345f, 0.358f};
    for (const Primaries & screen : {SRGB, Primaries{}, swapped, small, warm})
    {
        const ScreenConversion found = chooseConversion({.primaries = screen}, ScreenChoice::Automatic);
        EXPECT_EQ(found.source, ScreenSource::Standard);
        EXPECT_FALSE(found.matrix);
        EXPECT_EQ(chooseConversion({.primaries = screen}, ScreenChoice::Wide).source, ScreenSource::Assumed);
    }
}

TEST(ScreenColours, TheSystemIsNeverCorrectedASecondTime)
{
    for (const ScreenChoice choice : {ScreenChoice::Automatic, ScreenChoice::Standard, ScreenChoice::Wide})
    {
        const ScreenConversion found =
            chooseConversion({.is_managed = true, .profile = p3Profile(), .primaries = DISPLAY_P3}, choice);
        EXPECT_EQ(found.source, ScreenSource::Managed);
        EXPECT_FALSE(found.matrix);
    }
}

TEST(ScreenColours, AProfileIsUsedBeforeTheOwnData)
{
    Primaries other = DISPLAY_P3;
    other.green = {0.21f, 0.71f};
    const ScreenColours screen{.profile = p3Profile(), .primaries = other};
    const ScreenConversion automatic = chooseConversion(screen, ScreenChoice::Automatic);
    EXPECT_EQ(automatic.source, ScreenSource::Profile);
    expectP3(automatic.matrix, 0.002f);
    EXPECT_EQ(chooseConversion(screen, ScreenChoice::Wide).source, ScreenSource::OwnData);
    std::vector<uint8_t> cut = p3Profile();
    cut.resize(200);
    EXPECT_EQ(chooseConversion({.profile = cut, .primaries = other}, ScreenChoice::Automatic).source, ScreenSource::OwnData);
}
