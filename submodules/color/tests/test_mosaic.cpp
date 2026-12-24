#include <gtest/gtest.h>
#include <color/mosaic.h>

using color::MosaicInfo;

namespace
{
std::string coloursOf(const MosaicInfo & mosaic, int32_t side)
{
    std::string result;
    for (int32_t y = 0; y < side; ++y)
        for (int32_t x = 0; x < side; ++x)
            result += "RGB"[color::colourAt(mosaic, x + side, y + 2 * side)];
    return result;
}
}

TEST(Mosaic, GivesTheColourOfEveryPlace)
{
    EXPECT_EQ(coloursOf({.pattern = MosaicInfo::PATTERN_RGGB}, 2), "RGGB");
    EXPECT_EQ(coloursOf({.pattern = MosaicInfo::PATTERN_GRBG}, 2), "GRBG");
    EXPECT_EQ(coloursOf({.pattern = MosaicInfo::PATTERN_GBRG}, 2), "GBRG");
    EXPECT_EQ(coloursOf({.pattern = MosaicInfo::PATTERN_BGGR}, 2), "BGGR");

    MosaicInfo xtrans{.pattern = MosaicInfo::PATTERN_XTRANS};
    const std::string table = "GGRGGBGGBGGRBRGRBGGGBGGRGGRGGBRBGBRG";
    for (size_t i = 0; i < table.size(); ++i)
        xtrans.xtrans[i] = uint8_t(std::string("RGB").find(table[i]));
    EXPECT_EQ(coloursOf(xtrans, 6), table);

    for (const MosaicInfo & mosaic : {xtrans, MosaicInfo{.pattern = MosaicInfo::PATTERN_GBRG}})
        for (int32_t i = 0; i < 6; ++i)
            EXPECT_EQ(color::colourAt(color::startingAt(mosaic, i - 6, 5), 3, 4), color::colourAt(mosaic, i + 3, 9));
}
